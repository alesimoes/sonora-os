// SPDX-License-Identifier: GPL-3.0-or-later
//
// Spectral match closed loop (ADR-0379 §5), on a synthetic noise "guitar" and
// a target that is the same noise shaped by a known curve: filter, measure,
// update, at most kMaxPasses, until every bin from 25 Hz to 16 kHz is within
// the tolerance; and the full-range gate (capped lines, floor). Sample-count
// driven, no clock.
#include <algorithm>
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

// The owner's gate (2026-12-15): a source whose spectrum differs from the target
// over the whole guitar range, 25 Hz-16 kHz. The target asks +6 dB at 30 Hz,
// -8 dB at 60 Hz, +5 dB at 12 kHz, -6 dB at 15 kHz (all reachable), +20 dB
// across 1300-1500 Hz (past the +12 dB limit) and +6 dB across 7.0-7.5 kHz,
// where the source was cut 72 dB (under the floor: nothing to boost). Checks:
// every reachable live line within the tolerance, the 1300-1500 Hz lines
// reported with the gain they asked for and held at +12, the floor band never
// moved and reported, and the low and high ends actually moved.
double full_range_ask_db(double f) {
    auto bell = [&](double f0, double w, double g) {
        const double xx = std::log2(f / f0) / w;
        return g * std::exp(-0.5 * xx * xx);
    };
    auto band = [&](double lo, double hi, double g) {  // edges about a fiftieth of an octave wide: the whole ask inside
        return g / (1.0 + std::exp(-60.0 * std::log2(f / lo))) / (1.0 + std::exp(60.0 * std::log2(f / hi)));
    };
    return bell(30.0, 0.25, 6.0) + bell(60.0, 0.25, -8.0) + bell(12000.0, 0.2, 5.0) + bell(15000.0, 0.15, -6.0) + band(1300.0, 1500.0, 20.0) +
           band(7000.0, 7500.0, 6.0);
}

bool near_oct(double f, double lo, double hi, double oct) { return f > lo * std::pow(2.0, -oct) && f < hi * std::pow(2.0, oct); }

void test_full_range_gate() {
    const double rate = 48000.0;
    std::vector<float> x = guitar_like(8.0, rate);
    {   // the hole: three passes through -24 dB over 7.0-7.5 kHz
        GainCurve hole = flat_curve(rate);
        for (std::size_t k = 0; k < kBins; ++k) {
            const double f = double(k) * hole.bin_hz();
            if (f >= 7000.0 && f <= 7500.0) hole.gain_db[k] = float(kMinGainDb);
        }
        std::vector<float> ir;
        std::string err;
        check(design_filter(hole, Phase::Linear, ir, err), "hole filter: " + err);
        for (int i = 0; i < 3; ++i) {
            std::vector<float> y;
            check(apply_filter(x, ir, Phase::Linear, y, err), "hole applied: " + err);
            x.swap(y);
        }
    }
    std::vector<double> src, target;
    check(power_spectrum(x, src), "source measured");
    target = src;
    for (std::size_t k = 1; k < kBins; ++k) target[k] *= std::pow(10.0, full_range_ask_db(double(k) * rate / kFftSize) / 10.0);

    LoopSettings s;
    const LineMask mask = match_lines(src, rate, s);
    check(mask.lo * rate / kFftSize <= 25.5 && mask.hi * rate / kFftSize >= 15999.0, "the loop covers 25 Hz-16 kHz");
    const auto runs = floor_runs(mask, rate);
    bool hole_reported = false;
    for (const auto& r : runs) hole_reported = hole_reported || (r.first < 7100.0 && r.second > 7400.0);
    check(hole_reported, "the band under the floor is reported");

    GainCurve g = flat_curve(rate);
    PassResult r;
    std::vector<double> measured;
    for (int p = 0; p < 30; ++p) {
        std::vector<float> ir, y;
        std::string err;
        check(design_filter(g, Phase::Minimum, ir, err) && apply_filter(x, ir, Phase::Minimum, y, err), "rendered: " + err);
        check(power_spectrum(y, measured), "measured");
        r = update_curve(g, target, measured, s, mask);
        if (r.within) break;
    }
    std::fprintf(stderr, "  full range: residual %.2f dB at %.0f Hz, %zu lines capped\n", r.max_error_db, r.worst_hz, r.capped.size());

    // Every reachable live line within the tolerance, after the same level alignment the loop uses.
    const std::vector<double> t = smoothed_db(target, rate, s.octave_fraction), m = smoothed_db(measured, rate, s.octave_fraction);
    // Level aligned as the loop does it: the capped band does not set the level.
    double wsum = 0.0, dsum = 0.0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k)
        if (mask.live[k] && !near_oct(double(k) * rate / kFftSize, 1300.0, 1500.0, 1.0 / 6.0))
            wsum += measured[k], dsum += measured[k] * (t[k] - m[k]);
    const double offset = dsum / wsum;
    double worst = 0.0, worst_hz = 0.0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
        const double f = double(k) * rate / kFftSize;
        if (!mask.live[k] || near_oct(f, 1300.0, 1500.0, 1.0 / 6.0) || near_oct(f, 7000.0, 7500.0, 1.0 / 6.0)) continue;
        const double e = std::fabs(t[k] - m[k] - offset);
        if (e > worst) worst = e, worst_hz = f;
    }
    check(worst <= s.tolerance_db, "every reachable line from 25 Hz to 16 kHz within 1.5 dB (worst " + std::to_string(worst) + " dB at " +
                                       std::to_string(worst_hz) + " Hz)");

    // The capped lines: in the +20 dB band, asking past +12, held at +12.
    std::size_t in_band = 0;
    bool all_sane = !r.capped.empty();
    double most = -1e9;
    for (const CappedLine& c : r.capped) {
        if (c.hz >= 1300.0 && c.hz <= 1500.0) ++in_band;
        all_sane = all_sane && near_oct(c.hz, 1300.0, 1500.0, 1.0 / 6.0) && c.requested_db > kMaxGainDb &&
                   c.achieved_db <= kMaxGainDb && (c.hz < 1350.0 || c.hz > 1450.0 || std::fabs(c.achieved_db - kMaxGainDb) < 0.01);
        most = std::max(most, c.requested_db);
    }
    all_sane = all_sane && most > kMaxGainDb + 5.0;  // the band's middle asks nearly the whole +20
    check(in_band > 400, "the 1300-1500 Hz lines are reported as capped (" + std::to_string(in_band) + ")");
    check(all_sane, "each capped line carries its frequency, the gain it asked past +12 dB (up to over +17) and the gain it got (+12 dB inside the band; an edge line still climbing gets less)");

    // The floor band kept flat gain (one gain, the curve's level: never boosted
    // toward the +6 asked); the ends of the range moved.
    const float hole = g.gain_db[static_cast<std::size_t>(std::llround(7250.0 * kFftSize / rate))];
    bool flat = !mask.live[static_cast<std::size_t>(std::llround(7250.0 * kFftSize / rate))];
    for (std::size_t k = mask.lo; k <= mask.hi; ++k)
        if (!mask.live[k]) flat = flat && g.gain_db[k] == hole;
    check(flat && hole < g.gain_db[static_cast<std::size_t>(std::llround(400.0 * kFftSize / rate))] + 1.0f, "lines under the floor keep flat gain");
    auto gain_at = [&](double f) { return double(g.gain_db[static_cast<std::size_t>(std::llround(f * kFftSize / rate))]); };
    const double mid = gain_at(400.0);  // asked nothing there: the curve's own level
    std::fprintf(stderr, "  gains: 30 Hz %.1f, 60 Hz %.1f, 400 Hz %.1f, 1400 Hz %.1f, 12 kHz %.1f, 15 kHz %.1f\n", gain_at(30.0), gain_at(60.0), mid,
                 gain_at(1400.0), gain_at(12000.0), gain_at(15000.0));
    auto follows = [&](double f) { return std::fabs(gain_at(f) - mid - full_range_ask_db(f)) <= s.tolerance_db; };
    check(follows(30.0) && follows(60.0), "the match acts below 80 Hz (30 Hz up, 60 Hz down, each within the tolerance)");
    check(follows(12000.0) && follows(15000.0), "the match acts above 10 kHz (12 kHz up, 15 kHz down, each within the tolerance)");
    check(g.valid(), "the curve stays inside -24..+12 dB");
}

}  // namespace

int main() {
    test_loop_converges(Phase::Minimum);
    test_loop_converges(Phase::Linear);
    test_unreachable_reports_clamping();
    test_full_range_gate();
    if (g_fail == 0) std::puts("dsp_spectral_match_loop: ok");
    return g_fail == 0 ? 0 : 1;
}
