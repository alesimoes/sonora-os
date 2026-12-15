// SPDX-License-Identifier: GPL-3.0-or-later
//
// Spectral match closed loop (ADR-0379 §5), on a synthetic noise "guitar" and
// a target that is the same noise shaped by a known curve: filter, measure,
// update, at most kMaxPasses, until every bin from 80 Hz to 10 kHz is within
// the tolerance. Sample-count driven, no clock.
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/spectral_match/filter_design.h"
#include "sonora/spectral_match/match_loop.h"

using namespace sonora::spectral_match;

namespace {

int g_fail = 0;
void check(bool ok, const std::string& what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what.c_str()), ++g_fail;
}

// xorshift64*: the same bytes on every compiler.
struct Rng {
    std::uint64_t s = 0x9e3779b97f4a7c15ull;
    double next() {
        s ^= s >> 12, s ^= s << 25, s ^= s >> 27;
        return double((s * 0x2545f4914f6cdd1dull) >> 11) / 4503599627370496.0 - 1.0;
    }
};

// One-pole low-passed noise: a falling spectrum, as a guitar bus has.
std::vector<float> guitar_like(double seconds, double rate) {
    Rng r;
    std::vector<float> x(static_cast<std::size_t>(seconds * rate));
    double lp = 0.0;
    for (auto& v : x) {
        lp += 0.12 * (r.next() - lp);
        v = static_cast<float>(0.5 * lp + 0.05 * r.next());
    }
    return x;
}

void test_loop_converges(Phase phase) {
    const double rate = 48000.0;
    const std::vector<float> x = guitar_like(8.0, rate);
    std::vector<double> src_power, target_power;
    check(power_spectrum(x, src_power), "source measured");
    // The target: the source through a known curve (+8 dB at 2 kHz over 1/6 octave, -10 dB across 5-8 kHz).
    GainCurve want = flat_curve(rate);
    for (std::size_t k = 0; k < kBins; ++k) {
        const double f = double(k) * want.bin_hz();
        if (f <= 0.0) continue;
        const double xx = std::log2(f / 2000.0) / (1.0 / 6.0);
        double d = 8.0 * std::exp(-0.5 * xx * xx);
        // A shelf-like dip over 5-8 kHz with edges a twelfth of an octave wide: a step no filter can follow.
        d -= 10.0 / (1.0 + std::exp(-12.0 * std::log2(f / 5000.0) / 1.0)) / (1.0 + std::exp(12.0 * std::log2(f / 8000.0) / 1.0));
        want.gain_db[k] = static_cast<float>(d);
    }
    target_power = src_power;
    for (std::size_t k = 0; k < kBins; ++k) target_power[k] *= std::pow(10.0, double(want.gain_db[k]) / 10.0);

    GainCurve g = flat_curve(rate);
    LoopSettings s;
    PassResult r;
    int passes = 0;
    std::vector<double> first_err;
    for (; passes < kMaxPasses; ++passes) {
        std::vector<float> ir, y;
        std::string err;
        check(design_filter(g, phase, ir, err) && apply_filter(x, ir, phase, y, err), "pass rendered: " + err);
        std::vector<double> measured;
        check(power_spectrum(y, measured), "pass measured");
        r = update_curve(g, target_power, measured, s);
        if (passes == 0) check(r.max_error_db > 5.0, "the first pass starts far off (" + std::to_string(r.max_error_db) + " dB)");
        if (r.within) break;
    }
    std::fprintf(stderr, "  %s: %d passes, residual %.2f dB at %.0f Hz, clamped %zu\n", phase_name(phase), passes, r.max_error_db, r.worst_hz, r.clamped);
    check(r.within && passes < kMaxPasses, std::string(phase_name(phase)) + ": within 1.5 dB inside the pass limit");
    check(g.valid(), "the curve stays inside -24..+12 dB");
}

void test_unreachable_reports_clamping() {
    const double rate = 48000.0;
    const std::vector<float> x = guitar_like(8.0, rate);
    std::vector<double> src, target;
    check(power_spectrum(x, src), "measured");
    target = src;
    for (std::size_t k = 0; k < kBins; ++k)
        if (double(k) * rate / kFftSize > 3000.0 && double(k) * rate / kFftSize < 4000.0) target[k] *= std::pow(10.0, 4.0);  // +40 dB: past the limit
    GainCurve g = flat_curve(rate);
    LoopSettings s;
    PassResult r;
    for (int p = 0; p < 12; ++p) {
        std::vector<float> ir, y;
        std::string err;
        check(design_filter(g, Phase::Minimum, ir, err) && apply_filter(x, ir, Phase::Minimum, y, err), "rendered");
        std::vector<double> m;
        check(power_spectrum(y, m), "measured");
        r = update_curve(g, target, m, s);
    }
    check(!r.within, "a +40 dB ask is not met");
    check(r.clamped > 0, "and the bins that hit +12 dB are counted (filter precision spent)");
    check(g.valid(), "the curve never leaves its limits");
}

}  // namespace

int main() {
    test_loop_converges(Phase::Minimum);
    test_loop_converges(Phase::Linear);
    test_unreachable_reports_clamping();
    if (g_fail == 0) std::puts("dsp_spectral_match_loop: ok");
    return g_fail == 0 ? 0 : 1;
}
