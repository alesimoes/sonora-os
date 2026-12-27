// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match against its bars. Here: the plugin's output equals the NAM
// reference implementation's on the same networks (feather WaveNet and the
// LSTM 1x16 eco size) with every control at its default; with no model the
// input passes, delayed by exactly the reported latency, and the status
// says "no model installed"; the latency with a model at another rate; the
// gate and the trim EQ against their designs; and the common checks.
// suite_load.cpp has the load side: eco fallback, class E refusal, a
// change of model with no click.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/resample.h"
#include "sonora/measure/measure.h"
#include "sonora/native/tonematch.h"
#include "suite_load.h"
#include "test_data.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;
namespace td = tonematch_test;

std::string rate_name(double fs) { return std::to_string(static_cast<int>(fs)) + " Hz"; }

std::unique_ptr<Tonematch> loaded(const ampcab::NamModel& m, const ampcab::NamModel* eco = nullptr) {
    auto p = make_tonematch();
    // These checks compare outputs, so the load must not be timed out by a
    // loaded or instrumented machine; the budget has its own check.
    p->set_budget(tonematch::Budget{1e12, 1e12});
    std::string msg;
    p->load_models(m, eco, msg);
    return p;
}

double max_abs_diff(const std::vector<float>& a, const std::vector<float>& b, std::size_t lag = 0) {
    double e = 0.0;
    for (std::size_t n = lag; n < a.size() && n - lag < b.size(); ++n)
        e = std::max(e, static_cast<double>(std::fabs(a[n] - b[n - lag])));
    return e;
}

// The shipped path (processor, amp hand-over, kernel) against the oracle's
// output on input.f32, as in plan §7 "parity": the reference's prewarm is
// what the kernel's reset leaves, and every control is at unity.
void equivalence(Suite& s) {
    const std::vector<float> x = td::read_f32(td::data("input.f32"));
    const struct {
        const char* nam;
        const char* ref;
        const char* what;
    } cases[] = {{"feather.nam", "feather.ref.f32", "feather WaveNet"},
                 {"lstm_1x16.nam", "lstm_1x16.ref.f32", "eco LSTM 1x16"}};
    for (const auto& c : cases) {
        const ampcab::NamModel m = td::nam(c.nam);
        const std::vector<float> ref = td::read_f32(td::data(c.ref));
        for (std::uint32_t block : {64u, 37u}) {
            auto p = loaded(m);
            p->prepare(48000.0, 128, 1);
            measure::RenderOptions opt;
            opt.block = block;
            const Chans y = measure::render(*p, Chans{x}, {}, opt);
            const bool ok = ref.size() == x.size() && y[0].size() == x.size();
            const double e = ok ? max_abs_diff(y[0], ref) : 1.0;
            s.check_le(std::string("plugin vs the reference implementation, ") + c.what + ", block " +
                           std::to_string(block) + ": max |difference|",
                       e, s.bar("tonematch.equiv_abs"), "linear", "8192 samples, 48 kHz");
        }
    }
}

// No model: the input, delayed by what a 48 kHz model would need (the
// amp's resampler pair at 44.1 and 96 kHz), bit-exact, each channel its own
// (the noise is a different sequence on each side: the audit of 2026-12-27
// found the mono sum on both), and the status text.
void no_model(Suite& s) {
    for (double fs : measure::kRates) {
        auto p = make_tonematch();
        p->prepare(fs, 128, 2);
        const Chans x = measure::noise(fs, -6.0, 0.25, 5u);
        const Chans y = measure::render(*p, x);
        dsp::RatePlan plan;
        std::string err;
        const std::uint32_t want = dsp::plan_rates(fs, 48000.0, &plan, &err) ? plan.latency : 0;
        s.check("no model: reported latency is a 48 kHz model's, " + rate_name(fs), p->latency(), want,
                p->latency() == want, "samples");
        // No amplifier to sum into: each output is its own input, delayed.
        double e = 0.0, side_in = 0.0, side_out = 0.0;
        for (std::size_t c = 0; c < 2; ++c) {
            for (std::size_t n = p->latency(); n < y[c].size(); ++n)
                e = std::max(e, static_cast<double>(std::fabs(y[c][n] - x[c][n - p->latency()])));
        }
        for (std::size_t n = p->latency(); n < y[0].size(); ++n) {
            const double so = static_cast<double>(y[0][n]) - y[1][n];
            const double si = static_cast<double>(x[0][n - p->latency()]) - x[1][n - p->latency()];
            side_out += so * so;
            side_in += si * si;
        }
        s.check_le("no model: each channel is its own input delayed by the latency, max |difference|, " + rate_name(fs),
                   e, 1e-7, "linear");
        const double side_db = 10.0 * std::log10(side_out / side_in);
        s.check_le("no model: |level of L - R out against in|, " + rate_name(fs), std::fabs(side_db), 1e-6, "dB",
                   "a stereo track stays stereo (the mono sum left nothing: -216 dB measured)");
    }
    // The controls still act with no model, on each channel alone: an output
    // trim leaves the two sides as different as they came in.
    {
        const double fs = 48000.0;
        auto p = make_tonematch();
        measure::set(*p, "output_db", -6.0f);
        p->prepare(fs, 128, 2);
        Chans x = measure::sine(fs, 1000.0, -12.0, 0.5);
        const Chans other = measure::sine(fs, 3000.0, -12.0, 0.5);
        x[1] = other[1];  // 1 kHz on the left, 3 kHz on the right
        const Chans y = measure::render(*p, x);
        const auto from = static_cast<std::size_t>(0.25 * fs);
        const double left = measure::to_db(measure::rms(y[0], from)) - measure::to_db(measure::rms(x[0], from));
        const double right = measure::to_db(measure::rms(y[1], from)) - measure::to_db(measure::rms(x[1], from));
        s.check_le("no model, output -6 dB: |gain of the left's 1 kHz + 6|", std::fabs(left + 6.0), 0.01, "dB");
        s.check_le("no model, output -6 dB: |gain of the right's 3 kHz + 6|", std::fabs(right + 6.0), 0.01, "dB");
        // Nothing of the right's tone on the left: the channels are not
        // mixed. The amplitude of 3 kHz over whole periods of both tones.
        double re = 0.0, im = 0.0;
        for (std::size_t n = from; n < y[0].size(); ++n) {
            const double ph = 2.0 * dsp::kPi * 3000.0 * static_cast<double>(n) / fs;
            re += y[0][n] * std::cos(ph);
            im += y[0][n] * std::sin(ph);
        }
        const double leak = 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(y[0].size() - from);
        s.check_le("no model: the right's 3 kHz in the left output, amplitude", leak, 1e-6, "linear",
                   "0.063 when the two were summed");
    }
    for (double fs : measure::kRates) {
        auto p = make_tonematch();
        p->prepare(fs, 128, 2);
        const tonematch::Status st = p->status();
        s.check("no model: status says \"no model installed\", " + rate_name(fs), st.text == tonematch::kNoModelText,
                1, st.text == tonematch::kNoModelText && st.playing == tonematch::Variant::None, "", st.text);
    }
}

// A 48 kHz model in a 44.1 kHz session: the amp's resampler pair, reported.
void latency_resampled(Suite& s) {
    auto p = loaded(td::lstm(1, 8));
    p->prepare(44100.0, 128, 1);
    dsp::RatePlan plan;
    std::string err;
    const std::uint32_t want = dsp::plan_rates(44100.0, 48000.0, &plan, &err) ? plan.latency : 0;
    s.check("48 kHz model in a 44.1 kHz session: latency = the resampler pair's", p->latency(), want,
            p->latency() == want && want > 0 && p->status().playing == tonematch::Variant::Model, "samples");
    // Mix 0: the dry path alone must be the input delayed by that latency.
    measure::set(*p, "mix", 0.0f);
    p->reset();
    const Chans x = measure::noise(44100.0, -6.0, 0.25, 9u, 1);
    const Chans y = measure::render(*p, x);
    const double e = max_abs_diff(y[0], x[0], p->latency());
    s.check("mix 0, resampled model: the input delayed by the latency", e, 0.0, e == 0.0, "linear",
            "dry path aligned with the wet");
}

double tone_gain_db(Processor& p, double fs, double f, double dbfs) {
    p.reset();
    const Chans x = measure::sine(fs, f, dbfs, 0.6, 1);
    const Chans y = measure::render(p, x);
    const auto from = static_cast<std::size_t>(0.4 * fs);
    return measure::to_db(measure::rms(y[0], from)) - measure::to_db(measure::rms(x[0], from));
}

// The trim EQ on a model-less instance (the network out of the way):
// each band's gain where it acts against its matched design's analog
// target, and a far frequency left alone.
void trim_eq(Suite& s) {
    const double fs = 48000.0;
    const struct {
        const char* id;
        dsp::Shape shape;
        double hz, q, probe;
    } bands[] = {{"eq_low_db", dsp::Shape::LowShelf, tonematch::kEqLowHz, 0.7071067811865476, 40.0},
                 {"eq_low_mid_db", dsp::Shape::Peak, tonematch::kEqLowMidHz, tonematch::kEqBellQ, tonematch::kEqLowMidHz},
                 {"eq_high_mid_db", dsp::Shape::Peak, tonematch::kEqHighMidHz, tonematch::kEqBellQ, tonematch::kEqHighMidHz},
                 {"eq_high_db", dsp::Shape::HighShelf, tonematch::kEqHighHz, 0.7071067811865476, 15000.0}};
    for (const auto& b : bands) {
        auto p = make_tonematch();
        measure::set(*p, b.id, 6.0f);
        p->prepare(fs, 128, 1);
        const double got = tone_gain_db(*p, fs, b.probe, -18.0);
        const dsp::FilterSpec spec{b.shape, b.hz, b.q, 6.0};
        const double want = 20.0 * std::log10(std::abs(dsp::analog_response(spec, b.probe)));
        s.check_le(std::string("trim EQ ") + b.id + " +6 dB at " + std::to_string(static_cast<int>(b.probe)) +
                       " Hz: |measured - analog target|",
                   std::fabs(got - want), s.bar("tonematch.eq_db"), "dB", std::to_string(got) + " dB");
    }
}

// The gate: a quiet hum under the threshold is shut, a played note passes.
void gate(Suite& s) {
    const double fs = 48000.0;
    auto p = make_tonematch();
    measure::set(*p, "gate_threshold_db", -50.0f);
    p->prepare(fs, 128, 1);
    const double hum = tone_gain_db(*p, fs, 120.0, -70.0);
    const double note = tone_gain_db(*p, fs, 220.0, -20.0);
    s.check_le("gate -50 dB: a -70 dBFS hum is attenuated by at least", -hum >= 60.0 ? 0.0 : 60.0 + hum, 0.0, "dB",
               std::to_string(hum) + " dB");
    s.check_le("gate -50 dB: a -20 dBFS note passes, |gain|", std::fabs(note), 0.01, "dB");
}

}  // namespace

measure::Config tonematch_golden_config() {
    return {{"input_db", 6.0f}, {"gate_threshold_db", -70.0f}, {"eq_low_mid_db", -2.0f}, {"eq_high_db", 1.5f},
            {"output_db", -3.0f}, {"mix", 0.9f}};
}

int tonematch(const measure::Args& args) {
    Suite s("tonematch",
            // The common checks run on a mild seeded LSTM 1x8 (the amp's): the
            // zipper bars are about the controls, and a hotter network's
            // harmonics above 5 kHz are its effect, not a step. The feather
            // network is held to the reference in equivalence().
            [] { return std::unique_ptr<Processor>(loaded(td::lstm(1, 8)).release()); },
            args);
    equivalence(s);
    no_model(s);
    latency_resampled(s);
    trim_eq(s);
    gate(s);
    tonematch_load::eco_fallback(s);
    tonematch_load::refused(s);
    tonematch_load::change_of_model(s);
    const Config golden = tonematch_golden_config();
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden, "");
    measure::check_golden(s, golden);
    // Held to class E (ADR-0011 §3.5): the feather network, the gate and the
    // EQ together, cab off (its default; the cabinet is a share of the same
    // class, cab/quality.json).
    measure::check_cpu(s, golden, "", true);
    return s.finish();
}

}  // namespace sonora::native::suites
