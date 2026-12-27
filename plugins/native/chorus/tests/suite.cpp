// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chorus against its bars: the delay exact at zero depth, the
// modulation's range and period measured from an impulse train, and the
// common checks.
#include <cmath>
#include <string>

#include "sonora/measure/measure.h"
#include "sonora/native/chorus.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

void centre_delay(Suite& s) {
    for (double fs : measure::kRates) {
        auto p = s.make();
        measure::apply(*p, {{"depth", 0.0f}, {"delay", 10.0f}, {"voices", 1.0f}, {"mix", 100.0f}});
        p->prepare(fs, 128, 2);
        Chans x = measure::silence(fs, 0.1);
        x[0][100] = 1.0f;
        const Chans y = measure::render(*p, x);
        std::size_t pk = 0;
        for (std::size_t i = 0; i < y[0].size(); ++i) {
            if (std::fabs(y[0][i]) > std::fabs(y[0][pk])) pk = i;
        }
        const long err = static_cast<long>(pk) - 100 - std::lround(0.010 * fs);
        s.check("depth 0: impulse at the set delay (10 ms), " + std::to_string(static_cast<int>(fs)) + " Hz: error",
                static_cast<double>(err), 0.0, err == 0 && std::fabs(y[0][pk] - 1.0f) < 1e-6f, "samples");
    }
}

void modulation(Suite& s) {
    const double fs = 48000.0;
    const double rate = 2.0, depth_ms = 2.0, delay_ms = 10.0;
    auto p = s.make();
    measure::apply(*p, {{"rate", static_cast<float>(rate)}, {"depth", static_cast<float>(depth_ms)},
                        {"delay", static_cast<float>(delay_ms)}, {"voices", 1.0f}, {"mix", 100.0f}});
    p->prepare(fs, 128, 2);
    // An impulse every 20 ms; each comes back at the delay the LFO had.
    const std::size_t every = static_cast<std::size_t>(0.020 * fs);
    Chans x = measure::silence(fs, 2.0);
    for (std::size_t i = 0; i < x[0].size(); i += every) x[0][i] = 1.0f;
    const Chans y = measure::render(*p, x);
    double lo = 1e9, hi = -1e9;
    std::vector<double> d;
    for (std::size_t i = 0; i + every < x[0].size(); i += every) {
        std::size_t pk = i;
        for (std::size_t k = i; k < i + every; ++k) {
            if (std::fabs(y[0][k]) > std::fabs(y[0][pk])) pk = k;
        }
        // Parabolic refinement of the arrival.
        const double a = y[0][pk - 1], b = y[0][pk], c = y[0][pk + 1];
        const double off = 0.5 * (a - c) / (a - 2.0 * b + c);
        const double ms = (pk - i + off) / fs * 1e3;
        d.push_back(ms);
        lo = std::fmin(lo, ms);
        hi = std::fmax(hi, ms);
    }
    const double tol_ms = 2.0 / fs * 1e3;  // two samples
    s.check_le("modulation: shortest delay - (delay - depth)", std::fabs(lo - (delay_ms - depth_ms)), tol_ms, "ms");
    s.check_le("modulation: longest delay - (delay + depth)", std::fabs(hi - (delay_ms + depth_ms)), tol_ms, "ms");
    // Period from the upward crossings of the centre delay.
    std::vector<double> ups;
    for (std::size_t k = 1; k < d.size(); ++k) {
        if (d[k - 1] < delay_ms && d[k] >= delay_ms) {
            const double f = (delay_ms - d[k - 1]) / (d[k] - d[k - 1]);
            ups.push_back((k - 1 + f) * 0.020);
        }
    }
    const double period = ups.size() >= 2 ? (ups.back() - ups.front()) / (ups.size() - 1) : 0.0;
    s.check_le("modulation: period vs 1 / rate, |measured/set - 1|", std::fabs(period * rate - 1.0), 0.02, "ratio");
}

// ---- the Wide voicing (chorus.h) ---------------------------------------------

double correlation(const Chans& y, std::size_t from) {
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (std::size_t i = from; i < y[0].size(); ++i) {
        lr += static_cast<double>(y[0][i]) * y[1][i];
        ll += static_cast<double>(y[0][i]) * y[0][i];
        rr += static_cast<double>(y[1][i]) * y[1][i];
    }
    return lr / std::sqrt(ll * rr + 1e-300);
}

// One noise on both sides: whatever differs, the chorus made.
Chans mono_noise(double fs, double seconds) {
    Chans x = measure::noise(fs, -12.0, seconds, 91u, 1);
    x.push_back(x[0]);
    return x;
}

Chans run(Suite& s, const Config& c, const Chans& x, double fs) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, 128, 2);
    return measure::render(*p, x);
}

void wide_voicing(Suite& s) {
    const double fs = 48000.0;
    const auto from = static_cast<std::size_t>(0.5 * fs);
    const Chans x = mono_noise(fs, 4.0);
    // The three settings where Classic puts one set of voices on both sides.
    const float cases[3][2] = {{2.0f, 100.0f}, {4.0f, 50.0f}, {4.0f, 100.0f}};
    for (const auto& c : cases) {
        const std::string at = std::to_string(static_cast<int>(c[0])) + " voices, spread " +
                               std::to_string(static_cast<int>(c[1])) + " %";
        const Config base = {{"voices", c[0]}, {"spread", c[1]}, {"mix", 100.0f}};
        Config wide = base;
        wide.push_back({"voicing", 1.0f});
        s.info("Classic, wet, L/R correlation, " + at, correlation(run(s, base, x, fs), from), "",
               "the defect Wide was made for; kept for saved sessions");
        s.check_le("Wide, wet, |L/R correlation|, " + at, std::fabs(correlation(run(s, wide, x, fs), from)),
                   s.bar("wide.wet_correlation"), "");
    }
    // At the default mix a bass note keeps its level and so does the whole
    // programme. A 62.5 Hz note sits in the notch of the default 8 ms.
    const Chans note = measure::sine(fs, 62.5, -12.0, 4.0);
    const Chans low = run(s, {{"voicing", 1.0f}}, note, fs);
    double worst = 0.0;
    const auto win = static_cast<std::size_t>(0.080 * fs);  // five cycles
    for (std::size_t a = from; a + win <= low[0].size(); a += win) {
        worst = std::fmax(worst, std::fabs(measure::to_db(measure::rms(low[0], a, a + win) /
                                                          measure::rms(note[0], a, a + win))));
    }
    s.check_le("Wide, default: 62.5 Hz note, largest change of level in any 80 ms", worst, s.bar("wide.bass_db"), "dB");
    const auto level = [&](const Config& c) {
        return measure::to_db(measure::rms(run(s, c, x, fs)[0], from) / measure::rms(x[0], from));
    };
    s.check_le("Wide, default: noise, |change of level|", std::fabs(level({{"voicing", 1.0f}})),
               s.bar("wide.level_db"), "dB");
    s.check_le("Wide, wet, feedback 70 % against 0 %: noise, |change of level|",
               std::fabs(level({{"voicing", 1.0f}, {"mix", 100.0f}, {"feedback", 70.0f}}) -
                         level({{"voicing", 1.0f}, {"mix", 100.0f}})),
               s.bar("wide.feedback_db"), "dB");
}

}  // namespace

// The golden configuration, shared with the host tests (sonora-dsp-measure
// --host-fixture): the bundles are rendered through Sonora's hosts with it.
measure::Config chorus_golden_config() {
    return {{"rate", 1.3f}, {"depth", 3.0f}, {"delay", 12.0f}, {"voices", 3.0f},
            {"spread", 70.0f}, {"feedback", 20.0f}, {"mix", 60.0f}};
}

int chorus(const measure::Args& args) {
    Suite s("chorus", [] { return make_chorus(); }, args);
    centre_delay(s);
    modulation(s);
    wide_voicing(s);
    const Config golden = chorus_golden_config();
    measure::check_common(s, golden, {{"dry path, mix 0", {{"mix", 0.0f}}},
                                      {"Wide, dry path, mix 0", {{"voicing", 1.0f}, {"mix", 0.0f}}}});
    const Config wide = {{"voicing", 1.0f}, {"voices", 4.0f}, {"feedback", 30.0f}};
    measure::check_zipper(s, wide, ", Wide");
    measure::check_nonfinite(s, wide);
    measure::check_cpu(s, wide, ", Wide");
    return s.finish();
}

}  // namespace sonora::native::suites
