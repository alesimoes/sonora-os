// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's Shape stage and trim EQ against their bars (suite_load.h).
// No model is loaded: the Timbre stage passes the signal, so what is
// measured is Shape and the EQ alone. Each Shape control is a one-factor
// test (plan §7): only it moves, and its own effect shows.
#include <algorithm>
#include <cmath>
#include <complex>
#include <string>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/native/tonematch_drum.h"
#include "suite_load.h"

namespace sonora::native::suites::tonematch_drum_shape {

namespace {

using measure::Chans;
using measure::Suite;
namespace tmd = tonematch_drum;

constexpr double kFs = 48000.0;
constexpr double kPi = 3.141592653589793;

std::unique_ptr<TonematchDrum> shaped(std::initializer_list<std::pair<const char*, float>> controls) {
    auto p = make_tonematch_drum();
    for (const auto& kv : controls) measure::set(*p, kv.first, kv.second);
    p->prepare(kFs, 128, 1);
    return p;
}

double tone_gain_db(Processor& p, double f, double dbfs) {
    p.reset();
    const Chans x = measure::sine(kFs, f, dbfs, 0.6, 1);
    const Chans y = measure::render(p, x);
    const auto from = static_cast<std::size_t>(0.4 * kFs);
    return measure::to_db(measure::rms(y[0], from)) - measure::to_db(measure::rms(x[0], from));
}

// |X(f)| over [from, from + n), n a whole number of periods.
double dft_mag(const std::vector<float>& x, std::size_t from, std::size_t n, double f) {
    std::complex<double> acc = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        acc += static_cast<double>(x[from + i]) * std::polar(1.0, -2.0 * kPi * f * static_cast<double>(i) / kFs);
    return std::abs(acc) * 2.0 / static_cast<double>(n);
}

// A seeded synthetic kick (no record, no sample): a body sweeping 120 ->
// 50 Hz decaying in 150 ms, and a 2 ms click of noise, every 0.5 s.
std::vector<float> kicks(int hits, double rise_s = 0.0) {
    std::vector<float> x(static_cast<std::size_t>(hits * 0.5 * kFs), 0.0f);
    std::uint32_t seed = 12345u;
    for (int h = 0; h < hits; ++h) {
        const std::size_t at = static_cast<std::size_t>(h * 0.5 * kFs);
        double phase = 0.0;
        for (std::size_t i = 0; at + i < x.size() && i < static_cast<std::size_t>(0.45 * kFs); ++i) {
            const double t = i / kFs;
            phase += 2.0 * kPi * (50.0 + 70.0 * std::exp(-t / 0.03)) / kFs;
            double v = 0.5 * std::sin(phase) * std::exp(-t / 0.15);
            if (rise_s > 0.0) v *= 1.0 - std::exp(-t / rise_s);
            if (t < 0.002) {
                seed = seed * 1664525u + 1013904223u;
                v += 0.3 * (static_cast<double>(seed >> 8) / 16777216.0 - 0.5);
            }
            x[at + i] = static_cast<float>(v);
        }
    }
    return x;
}

double crest_db(const std::vector<float>& y) {
    return measure::to_db(measure::peak(y)) - measure::to_db(measure::rms(y));
}

void bells(Suite& s) {
    const struct {
        const char* freq_id;
        const char* gain_id;
        float hz;
        float db;
    } cases[] = {{"eq1_freq_hz", "eq1_gain_db", 60.0f, 6.0f},
                 {"eq2_freq_hz", "eq2_gain_db", 400.0f, -6.0f},
                 {"eq3_freq_hz", "eq3_gain_db", 2500.0f, 6.0f},
                 {"eq4_freq_hz", "eq4_gain_db", 8000.0f, -6.0f},
                 {"eq2_freq_hz", "eq2_gain_db", 1000.0f, 9.0f}};
    for (const auto& c : cases) {
        auto p = shaped({{c.freq_id, c.hz}, {c.gain_id, c.db}});
        const double got = tone_gain_db(*p, c.hz, -24.0);
        const dsp::FilterSpec spec{dsp::Shape::Peak, c.hz, tmd::kShapeBellQ, c.db};
        const double want = 20.0 * std::log10(std::abs(dsp::analog_response(spec, c.hz)));
        s.check_le(std::string("Shape bell ") + c.gain_id + " " + std::to_string(static_cast<int>(c.db)) + " dB at " +
                       std::to_string(static_cast<int>(c.hz)) + " Hz: |measured - analog target|",
                   std::fabs(got - want), s.bar("tonematch_drum.eq_db"), "dB", std::to_string(got) + " dB");
    }
}

void trim_eq(Suite& s) {
    const struct {
        const char* id;
        dsp::Shape shape;
        double hz, q, probe;
    } bands[] = {{"trim_low_db", dsp::Shape::LowShelf, tmd::kTrimLowHz, 0.7071067811865476, 30.0},
                 {"trim_low_mid_db", dsp::Shape::Peak, tmd::kTrimLowMidHz, tmd::kTrimBellQ, tmd::kTrimLowMidHz},
                 {"trim_high_mid_db", dsp::Shape::Peak, tmd::kTrimHighMidHz, tmd::kTrimBellQ, tmd::kTrimHighMidHz},
                 {"trim_high_db", dsp::Shape::HighShelf, tmd::kTrimHighHz, 0.7071067811865476, 15000.0}};
    for (const auto& b : bands) {
        auto p = shaped({{b.id, 6.0f}});
        const double got = tone_gain_db(*p, b.probe, -18.0);
        const dsp::FilterSpec spec{b.shape, b.hz, b.q, 6.0};
        const double want = 20.0 * std::log10(std::abs(dsp::analog_response(spec, b.probe)));
        s.check_le(std::string("trim EQ ") + b.id + " +6 dB at " + std::to_string(static_cast<int>(b.probe)) +
                       " Hz: |measured - analog target|",
                   std::fabs(got - want), s.bar("tonematch_drum.eq_db"), "dB", std::to_string(got) + " dB");
    }
}

void gate(Suite& s) {
    auto p = shaped({{"gate_threshold_db", -50.0f}});
    const double hum = tone_gain_db(*p, 120.0, -70.0);
    const double hit = tone_gain_db(*p, 220.0, -20.0);
    s.check("Shape gate -50 dB: a -70 dBFS bleed is attenuated by at least 60 dB", -hum, 60.0, -hum >= 60.0, "dB");
    s.check_le("Shape gate -50 dB: a -20 dBFS tone passes, |gain|", std::fabs(hit), 0.05, "dB");
}

void compressor(Suite& s) {
    auto p = shaped({{"comp_threshold_db", -30.0f}, {"comp_ratio", 4.0f}});
    const double g = tone_gain_db(*p, 1000.0, -6.0);
    // 24 dB over a 4:1 threshold is 18 dB of reduction on the static curve;
    // the bar leaves room for the detector's kind (peak or RMS).
    s.check("Shape compressor -30 dB 4:1: a -6 dBFS tone is reduced by at least 12 dB", -g, 12.0, -g >= 12.0, "dB");
}

void transient(Suite& s) {
    // The transient shaper boosts the 5-15 ms after an onset (its own suite,
    // attack_phase), so the probe's peak must fall there: a beater that
    // builds the body over a few ms (rise 2.5 ms, peak near 10 ms). A kick
    // peaking in the first 2 ms is gone before the boost arrives, and the
    // crest then moves by only about 1.3 dB whatever the wiring.
    const std::vector<float> x = kicks(4, 0.0025);
    auto flat = shaped({});
    auto punch = shaped({{"transient_attack_db", 9.0f}});
    const double c0 = crest_db(measure::render(*flat, Chans{x})[0]);
    const double c1 = crest_db(measure::render(*punch, Chans{x})[0]);
    s.check("Shape transient attack +9 dB: the kick's crest factor rises by at least 1.5 dB", c1 - c0, 1.5,
            c1 - c0 >= 1.5, "dB");
}

void saturator(Suite& s) {
    const double f = 100.0;
    const std::size_t from = static_cast<std::size_t>(0.25 * kFs), n = static_cast<std::size_t>(0.2 * kFs);
    const Chans x = measure::sine(kFs, f, -12.0, 0.6, 1);
    for (float drive : {0.0f, 24.0f}) {
        auto p = shaped({{"sat_drive_db", drive}});
        const std::vector<float> y = measure::render(*p, x)[0];
        const double h3 = measure::to_db(dft_mag(y, from, n, 3.0 * f) / dft_mag(y, from, n, f));
        if (drive == 0.0f)
            s.check_le("Shape drive 0 dB: the saturator is out, H3", h3, -120.0, "dBc");
        else
            s.check("Shape drive 24 dB: odd harmonics appear, H3", h3, -40.0, h3 >= -40.0, "dBc");
    }
}

// Amount 0 with every stage on is the input, exactly; 0.5 sits between.
void amount(Suite& s) {
    const std::vector<float> x = kicks(2);
    const std::initializer_list<std::pair<const char*, float>> on = {
        {"comp_threshold_db", -40.0f}, {"comp_ratio", 8.0f}, {"transient_attack_db", 6.0f},
        {"eq1_gain_db", 9.0f},         {"sat_drive_db", 18.0f}};
    auto p0 = shaped(on);
    measure::set(*p0, "shape_amount", 0.0f);
    p0->reset();
    const std::vector<float> y0 = measure::render(*p0, Chans{x})[0];
    double e = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) e = std::max(e, static_cast<double>(std::fabs(y0[i] - x[i])));
    s.check("Shape amount 0, every stage on: the input exactly", e, 0.0, e == 0.0, "linear");
    // Half way: the blend, sample for sample, of the input and the fully
    // shaped signal (the amount ramps only when it moves).
    auto p1 = shaped(on);
    const std::vector<float> y1 = measure::render(*p1, Chans{x})[0];
    auto ph = shaped(on);
    measure::set(*ph, "shape_amount", 0.5f);
    ph->reset();
    const std::vector<float> yh = measure::render(*ph, Chans{x})[0];
    double eh = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
        eh = std::max(eh, std::fabs(static_cast<double>(yh[i]) - 0.5 * (static_cast<double>(x[i]) + y1[i])));
    s.check_le("Shape amount 0.5: the half-way blend of the input and the shaped signal, max |error|", eh, 1e-6,
               "linear");
}

}  // namespace

void run(Suite& s) {
    bells(s);
    trim_eq(s);
    gate(s);
    compressor(s);
    transient(s);
    saturator(s);
    amount(s);
}

}  // namespace sonora::native::suites::tonematch_drum_shape
