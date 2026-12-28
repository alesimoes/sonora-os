// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Filter against its bars (quality.json, ADR-0415): the small-signal
// response and the wet path's latency against the analytic ladder, the
// self-oscillation, the decay under it, the envelope both ways, stability
// under abuse, aliasing, then the common checks.
#include <cmath>
#include <complex>
#include <string>
#include <vector>

#include "../src/envelope.h"
#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/filter.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

std::string hz_name(double fs) { return std::to_string(static_cast<int>(fs)) + " Hz"; }

// An impulse small enough to leave the saturator linear.
void response(Suite& s) {
    const float kImpulse = 0.01f;
    for (double fs : measure::kRates) {
        for (float quality : {3.0f, 1.0f}) {
            for (int poles : {2, 4}) {
                auto p = s.make();
                measure::apply(*p, {{"cutoff", 800.0f}, {"resonance", 50.0f}, {"poles", poles == 4 ? 1.0f : 0.0f},
                                    {"quality", quality}});
                p->prepare(fs, 128, 2);
                Chans x = measure::silence(fs, 1.0);
                x[0][0] = x[1][0] = kImpulse;
                Chans y = measure::render(*p, x);
                for (float& v : y[0]) v /= kImpulse;
                double mag = 0.0, phase = 0.0;
                for (double f : {30.0, 100.0, 400.0, 800.0, 1600.0, 3200.0, 6400.0, 12000.0}) {
                    const auto want = ladder::small_signal(f, fs, ladder::oversampling_factor(quality), 800.0, 50.0, poles);
                    const double want_db = 20.0 * std::log10(std::abs(want));
                    if (want_db < s.bar("response_floor_db")) continue;
                    const auto got = measure::response_db_deg(y[0], f, fs, static_cast<double>(p->latency()));
                    mag = std::fmax(mag, std::fabs(got.first - want_db));
                    const double d = std::remainder(got.second - std::arg(want) * 180.0 / dsp::kPi, 360.0);
                    phase = std::fmax(phase, std::fabs(d));
                }
                const std::string what = std::to_string(poles) + " poles, quality " +
                                         std::to_string(static_cast<int>(quality)) + ", " + hz_name(fs);
                s.check_le("magnitude vs the ladder, " + what, mag, s.bar("response_db"), "dB");
                s.check_le("phase after the latency, " + what, phase, s.bar("phase_deg"), "deg");
            }
        }
    }
}

double frequency_of(const std::vector<float>& y, std::size_t from, double fs) {
    std::vector<double> ups;
    for (std::size_t i = from + 1; i < y.size(); ++i) {
        if (y[i - 1] < 0.0f && y[i] >= 0.0f) ups.push_back(static_cast<double>(i - 1) + -y[i - 1] / (y[i] - y[i - 1]));
    }
    if (ups.size() < 3) return 0.0;
    return fs * static_cast<double>(ups.size() - 1) / (ups.back() - ups.front());
}

void oscillation(Suite& s) {
    for (double fs : measure::kRates) {
        for (double cutoff : {200.0, 1000.0, 6000.0}) {
            auto p = s.make();
            measure::apply(*p, {{"cutoff", static_cast<float>(cutoff)}, {"resonance", 100.0f}});
            p->prepare(fs, 128, 2);
            const Chans y = measure::render(*p, measure::silence(fs, 3.0));
            const auto from = static_cast<std::size_t>(2.0 * fs);
            const std::string what = std::to_string(static_cast<int>(cutoff)) + " Hz cutoff, " + hz_name(fs);
            s.check_le("self-oscillation frequency, " + what,
                       std::fabs(frequency_of(y[0], from, fs) / cutoff - 1.0), s.bar("osc_freq_ratio"), "ratio");
            const double level = measure::to_db(measure::peak(y[0], from));
            s.check("self-oscillation level, " + what, level, s.bar("osc_max_dbfs"),
                    level >= s.bar("osc_min_dbfs") && level <= s.bar("osc_max_dbfs"), "dBFS");
        }
        auto p = s.make();
        measure::apply(*p, {{"cutoff", 1000.0f}, {"resonance", 80.0f}});
        p->prepare(fs, 128, 2);
        Chans x = measure::silence(fs, 2.0);
        x[0][0] = x[1][0] = 0.5f;
        const Chans y = measure::render(*p, x);
        s.check_le("under the edge an impulse dies away, " + hz_name(fs),
                   measure::to_db(measure::peak(y[0], static_cast<std::size_t>(1.5 * fs))), s.bar("decay_dbfs"), "dBFS");
    }
}

// A 4 kHz tone through a 200 Hz filter: shut with no envelope, open with the
// envelope five octaves up, and the other way round from 6.4 kHz downwards.
void envelope(Suite& s) {
    const double fs = 48000.0;
    const Chans x = measure::sine(fs, 4000.0, -12.0, 1.0);
    auto level = [&](float cutoff, float amount, float speed) {
        auto p = s.make();
        measure::apply(*p, {{"cutoff", cutoff}, {"resonance", 0.0f}, {"env_amount", amount}, {"env_sens", 36.0f},
                            {"response", speed}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, x);
        const auto from = static_cast<std::size_t>(0.5 * fs);
        return measure::to_db(measure::rms(y[0], from) / measure::rms(x[0], from));
    };
    for (float speed : {0.0f, 1.0f}) {
        const std::string what = speed > 0.5f ? ", fast" : ", smooth";
        s.check_le("envelope 0: 4 kHz shut by a 200 Hz cutoff" + what, level(200.0f, 0.0f, speed),
                   s.bar("envelope_shut_db"), "dB");
        const double open = level(400.0f, 5.0f, speed);
        s.check("envelope +5 octaves opens it" + what, open, -s.bar("envelope_open_db"),
                open >= -s.bar("envelope_open_db"), "dB");
        s.check_le("envelope -5 octaves shuts an open filter" + what, level(6400.0f, -5.0f, speed),
                   s.bar("envelope_shut_db"), "dB");
    }
}

// ---- what each control says -------------------------------------------------------

// The last sample of a constant input of `level`: the DC gain and whatever
// the saturator does to it.
double settled(const Suite& s, double level, const Config& c) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(48000.0, 128, 2);
    Chans x = measure::silence(48000.0, 0.5);
    for (auto& ch : x)
        for (float& v : ch) v = static_cast<float>(level);
    return measure::render(*p, x)[0].back();
}

// The gain at f of a square wave of +-level: its magnitude is constant, so
// the envelope settles on `level` exactly and the cutoff holds still.
double held_gain_db(const Suite& s, double f, double level, const Config& c) {
    const double fs = 48000.0;
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, 128, 2);
    const auto period = static_cast<std::size_t>(std::lround(fs / f));
    Chans x = measure::silence(fs, 2.0);
    for (auto& ch : x)
        for (std::size_t i = 0; i < ch.size(); ++i) ch[i] = static_cast<float>(i % period < period / 2 ? level : -level);
    const Chans y = measure::render(*p, x);
    std::complex<double> in = 0.0, out = 0.0;
    for (std::size_t i = x[0].size() / 2; i < x[0].size(); ++i) {
        const auto e = std::polar(1.0, -dsp::kTwoPi * static_cast<double>(i % period) / static_cast<double>(period));
        in += static_cast<double>(x[0][i]) * e;
        out += static_cast<double>(y[0][i]) * e;
    }
    return 20.0 * std::log10(std::abs(out) / std::abs(in));
}

void controls(Suite& s) {
    // Each pole is 3 dB down at the cutoff's number.
    double cut = 0.0;
    for (float hz : {50.0f, 1000.0f, 12800.0f}) {
        for (float quality : {3.0f, 1.0f}) {
            for (float poles : {0.0f, 1.0f}) {
                auto p = s.make();
                measure::apply(*p, {{"cutoff", hz}, {"resonance", 0.0f}, {"poles", poles}, {"quality", quality}});
                p->prepare(48000.0, 128, 2);
                Chans x = measure::silence(48000.0, 1.0);
                x[0][0] = x[1][0] = 0.01f;
                Chans y = measure::render(*p, x);
                for (float& v : y[0]) v *= 100.0f;
                const double got = measure::response_db_deg(y[0], hz, 48000.0).first;
                cut = std::fmax(cut, std::fabs(got - (poles > 0.5f ? -12.04 : -6.02)));
            }
        }
    }
    s.check_le("cutoff: -3 dB a pole at its number, worst error", cut, s.bar("control_db"), "dB");

    // Resonance: the passband loses as the feedback k = 4.5 r says, half given back.
    double res = 0.0;
    for (float r : {0.0f, 50.0f, 80.0f}) {
        const double k = 0.045 * r, want = (1.0 + 0.5 * k) / (1.0 + k);
        const double got = settled(s, 1e-3, {{"resonance", r}}) / 1e-3;
        res = std::fmax(res, std::fabs(20.0 * std::log10(got / want)));
    }
    s.check_le("resonance: passband gain error", res, s.bar("control_db"), "dB");

    // Drive goes into the saturator and comes back out.
    double drive = 0.0;
    for (float d : {0.0f, 12.0f, 24.0f}) {
        const double g = dsp::db_to_gain(d);
        const double got = settled(s, 0.1, {{"resonance", 0.0f}, {"drive", d}});
        drive = std::fmax(drive, std::fabs(got - std::tanh(0.1 * g) / g));
    }
    s.check_le("drive: distance from tanh(g x) / g", drive, 1e-5, "FS");

    const double out = settled(s, 1e-3, {{"resonance", 0.0f}, {"output", -6.0f}}) / 1e-3;
    s.check_le("output -6 dB: gain error", std::fabs(20.0 * std::log10(out) + 6.0), s.bar("control_db"), "dB");

    // Mix: with the wet far below a 12 kHz tone, what is left is 1 - mix.
    auto mix = s.make();
    measure::apply(*mix, {{"cutoff", 50.0f}, {"resonance", 0.0f}, {"mix", 25.0f}});
    mix->prepare(48000.0, 128, 2);
    const Chans x = measure::sine(48000.0, 12000.0, -12.0, 1.0);
    const Chans y = measure::render(*mix, x);
    const double dry = measure::rms(y[0], 24000) / measure::rms(x[0], 24000);
    s.check_le("mix 25 %: dry share error", std::fabs(dry - 0.75), 0.005, "ratio");

    // Envelope amount is in octaves, sensitivity in dB: a held level L moves
    // the cutoff by amount * L * 10^(sens / 20) octaves.
    double env = 0.0;
    struct Move {
        float cutoff, amount, sens;
    };
    for (const Move m : {Move{200.0f, 4.0f, 34.0f}, Move{3200.0f, -4.0f, 34.0f}, Move{400.0f, 2.0f, 28.0f}}) {
        const double level = 0.01;
        const double hz = m.cutoff * std::exp2(m.amount * level * dsp::db_to_gain(m.sens));
        const double want = 20.0 * std::log10(std::abs(ladder::small_signal(800.0, 48000.0, 1, hz, 0.0, 4)));
        const double got = held_gain_db(s, 800.0, level,
                                        {{"cutoff", m.cutoff}, {"resonance", 0.0f}, {"env_amount", m.amount},
                                         {"env_sens", m.sens}});
        env = std::fmax(env, std::fabs(got - want));
    }
    s.check_le("envelope: gain where amount and sensitivity put the cutoff", env, s.bar("control_db"), "dB");

    // Response: the two time constants, to the millisecond.
    const double attack_ms[] = {15.0, 1.0}, release_ms[] = {250.0, 60.0};
    double times = 0.0;
    for (int m : {0, 1}) {
        ladder::Envelope e;
        e.prepare(48000.0);
        double up = 0.0, down = 0.0;
        for (long i = 0; i < std::lround(48.0 * attack_ms[m]); ++i) up = e.tick(1.0, m);
        for (long i = 0; i < 96000; ++i) e.tick(1.0, m);
        for (long i = 0; i < std::lround(48.0 * release_ms[m]); ++i) down = e.tick(0.0, m);
        times = std::fmax(times, std::fabs(up - (1.0 - std::exp(-1.0))));
        times = std::fmax(times, std::fabs(down - std::exp(-1.0)));
    }
    s.check_le("response: level after one attack and one release time", times, 0.005, "ratio");
}

// Hot noise, everything at maximum, the cutoff and poles jumping each 10 ms.
void stability(Suite& s) {
    for (double fs : measure::kRates) {
        for (float quality : {0.0f, 1.0f, 2.0f, 3.0f}) {
            auto p = s.make();
            measure::apply(*p, {{"resonance", 100.0f}, {"drive", 24.0f}, {"env_amount", 5.0f}, {"env_sens", 36.0f},
                                {"response", 1.0f}, {"quality", quality}});
            p->prepare(fs, 128, 2);
            std::vector<measure::Event> ev;
            const auto step = static_cast<std::uint64_t>(0.01 * fs);
            for (std::uint64_t i = 0; i < 100; ++i) {
                ev.push_back({i * step, ladder::kCutoff, i % 2 == 0 ? 50.0f : 12800.0f});
            }
            const Chans y = measure::render(*p, measure::noise(fs, 24.0, 1.0, 3u), ev);
            double worst = 0.0;
            bool finite = true;
            for (const auto& ch : y) {
                for (float v : ch) finite = finite && std::isfinite(v);
                worst = std::fmax(worst, measure::peak(ch));
            }
            const std::string what = "quality " + std::to_string(static_cast<int>(quality)) + ", " + hz_name(fs);
            s.check_le("stability, peak under abuse, " + what, finite ? worst : 1e9, s.bar("max_abs"), "linear");
        }
    }
}

void aliasing(Suite& s) {
    const double fs = 48000.0;
    for (float quality : {3.0f, 1.0f, 2.0f}) {
        auto p = s.make();
        measure::apply(*p, {{"cutoff", 12800.0f}, {"resonance", 0.0f}, {"drive", 12.0f}, {"quality", quality}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, measure::sine(fs, 5000.0, -18.0, 2.0));
        const double a = measure::alias_dbc(y[0], static_cast<std::size_t>(fs), fs, 5000.0);
        const std::string what = "aliasing, 5 kHz, drive 12 dB, quality " + std::to_string(static_cast<int>(quality));
        if (quality == 1.0f) s.check_le(what, a, s.bar("aliasing_dbc"), "dBc");
        else s.info(what, a, "dBc");
    }
}

}  // namespace

measure::Config filter_golden_config() {
    return {{"cutoff", 800.0f}, {"resonance", 60.0f}, {"env_amount", 2.0f}, {"drive", 6.0f}, {"quality", 1.0f}};
}

int filter(const measure::Args& args) {
    Suite s("filter", [] { return make_filter(); }, args);
    response(s);
    oscillation(s);
    envelope(s);
    controls(s);
    stability(s);
    aliasing(s);
    const Config golden = filter_golden_config();
    // Latency by cross-correlation on the dry path: a low-pass delays its own
    // signal; the wet path's latency is the phase check above.
    const Config zip = {{"cutoff", 1000.0f}, {"resonance", 30.0f}, {"env_amount", 1.0f}};
    measure::check_common(s, golden,
                          {{"dry path, off", {{"mix", 0.0f}}},
                           {"dry path, 2x", {{"mix", 0.0f}, {"quality", 0.0f}}},
                           {"dry path, 4x", {{"mix", 0.0f}, {"quality", 1.0f}}},
                           {"dry path, 8x", {{"mix", 0.0f}, {"quality", 2.0f}}}},
                          &zip);
    return s.finish();
}

}  // namespace sonora::native::suites
