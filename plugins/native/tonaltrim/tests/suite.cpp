// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim (the wrapper, ADR-0333 slice B) against its bars. The core's
// own behaviour (decisions, determinism, the FIR) is tested without a host
// in test_*.cpp; here the processor is measured as a host sees it: exact
// latency, the +/-3 dB ceiling at the output, block-size independence, the
// level-matched A/B, the M/S side ceiling, and the harness's common checks.
#include <algorithm>
#include <cmath>
#include <string>

#include "sonora/measure/measure.h"
#include "sonora/native/tonaltrim.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;
constexpr double kLiveLatency = 256.0;  // samples at 48 kHz (core.h)

// The tonal corrector's memory is 3 s: the steady state needs a few of them.
double quick_seconds() { return measure::quick() ? 8.0 : 16.0; }

Chans run(Suite& s, const Config& c, const Chans& x, std::uint32_t block = 128, double fs = kFs) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, block, static_cast<std::uint32_t>(x.size()));
    measure::RenderOptions opt;
    opt.block = block;
    return measure::render(*p, x, {}, opt);
}

double power_db(const std::vector<float>& y, std::size_t from) {
    double s = 0.0;
    for (std::size_t i = from; i < y.size(); ++i) s += static_cast<double>(y[i]) * y[i];
    return 10.0 * std::log10(s / static_cast<double>(y.size() - from) + 1e-30);
}

// Gain of an octave band of y over x, in dB, from `from` on.
double band_gain_db(const std::vector<float>& x, const std::vector<float>& y, double band_hz, std::size_t from) {
    const auto bx = measure::octave_band(x, kFs, band_hz), by = measure::octave_band(y, kFs, band_hz);
    double sx = 0.0, sy = 0.0;
    for (std::size_t i = from; i < bx.size(); ++i) {
        sx += bx[i] * bx[i];
        sy += by[i] * by[i];
    }
    return 10.0 * std::log10(sy / sx);
}

const double kBands[] = {63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0};

double worst_band_gain(const Chans& x, const Chans& y, std::size_t from, double* largest = nullptr) {
    double worst = 0.0;
    for (double b : kBands) worst = std::fmax(worst, std::fabs(band_gain_db(x[0], y[0], b, from)));
    if (largest != nullptr) *largest = worst;
    return worst;
}

// depth 0 is a flat linear-phase FIR: the input, delayed by the latency.
void identity(Suite& s) {
    const Chans x = measure::noise(kFs, -6.0, 2.0, 3);
    const Chans y = run(s, {{"depth", 0.0f}, {"match", 0.0f}}, x);
    const auto lat = static_cast<std::size_t>(kLiveLatency);
    double worst = 0.0;
    for (std::size_t c = 0; c < 2; ++c) {
        for (std::size_t i = lat; i < x[c].size(); ++i) {
            worst = std::fmax(worst, std::fabs(static_cast<double>(y[c][i]) - x[c][i - lat]));
        }
    }
    s.check_le("depth 0: |out - input delayed by 256|, stereo", worst, s.bar("identity_abs"), "abs");
    const Chans xm = measure::noise(kFs, -6.0, 2.0, 3, 1);
    const Chans ym = run(s, {{"depth", 0.0f}, {"match", 0.0f}}, xm);
    double wm = 0.0;
    for (std::size_t i = lat; i < xm[0].size(); ++i) {
        wm = std::fmax(wm, std::fabs(static_cast<double>(ym[0][i]) - xm[0][i - lat]));
    }
    s.check_le("depth 0: the same on one channel", wm, s.bar("identity_abs"), "abs");
}

// White noise is far from the pink target, so the correctors push every
// band to the ceiling; the output must stay inside it.
void ceiling(Suite& s) {
    const Chans x = measure::noise(kFs, -12.0, quick_seconds(), 5);
    double largest = 0.0;
    const std::size_t from = x[0].size() / 2;
    for (double range : {3.0, 1.5}) {
        const Chans y = run(s, {{"depth", 100.0f}, {"tonal", 100.0f}, {"range", static_cast<float>(range)}, {"match", 0.0f}}, x);
        const double worst = worst_band_gain(x, y, from, &largest);
        s.check_le("range " + std::to_string(range) + " dB on white noise: worst octave-band |gain| - range",
                   worst - range, s.bar("ceiling_excess_db"), "dB", "worst band " + std::to_string(worst) + " dB");
        if (range == 3.0) {
            s.check("range 3 dB on white noise: the trim acts (largest band move)", largest, s.bar("acts_min_db"),
                    largest >= s.bar("acts_min_db"), "dB");
        }
    }
}

// Pure side in M/S: the side channel's ceiling is 1.5 dB whatever the range.
void side_ceiling(Suite& s) {
    Chans x = measure::noise(kFs, -12.0, quick_seconds(), 9);
    for (std::size_t i = 0; i < x[0].size(); ++i) x[1][i] = -x[0][i];
    const Chans y = run(s, {{"depth", 100.0f}, {"tonal", 100.0f}, {"range", 3.0f}, {"stereo", 1.0f}, {"match", 0.0f}}, x);
    const double worst = worst_band_gain(x, y, x[0].size() / 2);
    s.check_le("M/S, pure side, range 3 dB: worst octave-band |gain| - 1.5 dB", worst - 1.5, s.bar("ceiling_excess_db"),
               "dB", "worst band " + std::to_string(worst) + " dB");
}

// Play = bounce: the output is a function of the stream, not of the host's
// block (the core's grid, plus the wrapper's per-sample level match).
void block_independence(Suite& s) {
    const Chans x = measure::noise(kFs, -12.0, 2.0, 7);
    const Config c = {{"depth", 100.0f}, {"tonal", 70.0f}, {"match", 1.0f}};
    const Chans ref = run(s, c, x, 128);
    double worst = 0.0;
    for (std::uint32_t b : {32u, 127u, 512u}) {
        const Chans y = run(s, c, x, b);
        for (std::size_t ch = 0; ch < 2; ++ch) {
            for (std::size_t i = 0; i < x[ch].size(); ++i) {
                worst = std::fmax(worst, std::fabs(static_cast<double>(y[ch][i]) - ref[ch][i]));
            }
        }
    }
    s.check_le("blocks of 32, 127 and 512 against 128: max |difference|", worst, s.bar("block_diff"), "abs");
}

// Level match: the wet path's 3 s power follows the dry one's.
void level_match(Suite& s) {
    const double seconds = quick_seconds() + 4.0;
    const Chans x = measure::noise(kFs, -12.0, seconds, 13);
    const std::size_t from = x[0].size() - static_cast<std::size_t>(3.0 * kFs);
    const Config base = {{"depth", 100.0f}, {"tonal", 100.0f}, {"match", 0.0f}};
    const double dry = power_db(x[0], from);
    Config on = base;
    on.push_back({"match", 1.0f});
    const double off_db = power_db(run(s, base, x)[0], from) - dry;
    const double on_db = power_db(run(s, on, x)[0], from) - dry;
    s.check("level match off: white noise loses level (the test is meaningful)", std::fabs(off_db),
            s.bar("match_off_min_db"), std::fabs(off_db) >= s.bar("match_off_min_db"), "dB");
    s.check_le("level match on: |wet power - dry power| over the last 3 s", std::fabs(on_db), s.bar("match_db"), "dB",
               "off: " + std::to_string(off_db) + " dB");
}

// A mono instance has the same latency and stays inside the ceiling.
void one_channel(Suite& s) {
    const Chans x = measure::noise(kFs, -12.0, quick_seconds(), 17, 1);
    auto p = s.make();
    measure::apply(*p, {{"depth", 100.0f}, {"tonal", 100.0f}, {"match", 0.0f}});
    p->prepare(kFs, 128, 1);
    s.check("mono: latency equals the stereo figure", static_cast<double>(p->latency()), kLiveLatency,
            p->latency() == static_cast<std::uint32_t>(kLiveLatency), "samples");
    const Chans y = measure::render(*p, x);
    s.check_le("mono, white noise: worst octave-band |gain| - 3 dB", worst_band_gain(x, y, x[0].size() / 2) - 3.0,
               s.bar("ceiling_excess_db"), "dB");
}

}  // namespace

measure::Config tonaltrim_golden_config() {
    // Level match by name: it is on by default since 2026-12-27, and the
    // golden files were made without it.
    return {{"depth", 100.0f}, {"tonal", 70.0f}, {"speed", 2.0f}, {"match", 0.0f}};
}

int tonaltrim(const measure::Args& args) {
    Suite s("tonaltrim", [] { return make_tonaltrim(); }, args);
    identity(s);
    ceiling(s);
    side_ceiling(s);
    block_independence(s);
    level_match(s);
    one_channel(s);
    const Config golden = tonaltrim_golden_config();
    measure::check_latency(s, {{"default", {}}, {"mid/side", {{"stereo", 1.0f}}}});
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden);
    measure::check_golden(s, golden);
    measure::check_cpu(s, golden, "");
    return s.finish();
}

}  // namespace sonora::native::suites
