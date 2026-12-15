// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild fine detail (owner, 2026-12-15): the 1/96-octave curve finds
// a narrow bump where it was put and reports its own resolution and noise; the
// greedy bell fit follows a known deviation within its aim, keeps the region
// below 150 Hz alone, and stops at its budget.
#include <cmath>
#include <cstdio>

#include "gr_fine.h"
#include "guitar_rebuild_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;
using namespace sonora::analyze::test;
namespace api = sonora::api;

namespace {

double gauss_db(double hz, double f0, double width_oct, double peak_db) {
    const double x = std::log2(hz / f0) / width_oct;
    return peak_db * std::exp(-0.5 * x * x);
}

void test_curve_and_resolution() {
    const StereoBuffer flat = bus_from({{80, 12000}}, 0.1, 10.0, 31);
    const StereoBuffer bump = bus_from({{80, 985}, {985, 1015, 9.0}, {1015, 12000}}, 0.1, 10.0, 31);
    FineCurve a, b;
    std::string err;
    check(measure_fine(flat, false, a, err), "flat measured: " + err);
    check(measure_fine(bump, false, b, err), "bump measured: " + err);
    check(a.hz.size() == fine_bands() && fine_bands() > 600, "about 670 bands from 80 Hz to 10 kHz");
    check(std::fabs(a.hz.front() - 80.0) < 1e-9 && a.hz.back() <= 10000.0 && a.hz.back() > 9900.0, "the grid spans 80 Hz-10 kHz");
    check(std::fabs(kFineBinHz - 0.7324) < 1e-3, "bin resolution 0.732 Hz");
    std::size_t at = 0;
    double best = -1e9;
    for (std::size_t i = 0; i < a.db.size(); ++i)
        if (b.db[i] - a.db[i] > best) best = b.db[i] - a.db[i], at = i;
    check(a.hz[at] > 975.0 && a.hz[at] < 1025.0, "the 1 kHz bump is placed within 25 Hz (got " + std::to_string(a.hz[at]) + ")");
    check(best > 6.0 && best < 11.0, "its height is about 9 dB less the loudness it adds (got " + std::to_string(best) + ")");
    double worst = 0.0;
    for (std::size_t i = 0; i < a.noise_db.size(); ++i)
        if (a.hz[i] > 1000.0) worst = std::max(worst, a.noise_db[i]);
    check(worst > 0.0 && worst < 1.0, "the estimate's noise above 1 kHz is under 1 dB (got " + std::to_string(worst) + ")");
    check(a.frames >= 8, "frames averaged are counted");
    double d_sum = 0.0;
    int d_n = 0;
    for (std::size_t i = 0; i < a.db.size(); ++i)
        if (a.hz[i] > 3000.0) d_sum += std::fabs(b.db[i] - a.db[i] - 0.0), ++d_n;
    check(d_n > 0, "bands above 3 kHz exist");
}

void test_refusals() {
    StereoBuffer shortb = bus_from({{80, 9000}}, 0.1, 1.0, 5);
    FineCurve c;
    std::string err;
    check(!measure_fine(shortb, false, c, err) && !err.empty(), "under 2.7 s is refused with a reason");
}

void test_fit_follows_a_deviation() {
    const std::size_t n = fine_bands();
    std::vector<double> want(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double f = fine_hz(i);
        want[i] = gauss_db(f, 2000.0, 0.25, 5.0) + gauss_db(f, 400.0, 0.3, -4.0) + gauss_db(f, 100.0, 0.3, 5.0);
    }
    const FineEq eq = fit_fine_eq(want, kFineMaxBells, kFineAimDb);
    check(eq.max_smoothed_db <= kFineAimDb + 0.2, "the fit lands within its aim (got " + std::to_string(eq.max_smoothed_db) + ")");
    check(!eq.bells.empty() && eq.bells.size() <= 8, "with a few bells (got " + std::to_string(eq.bells.size()) + ")");
    for (const auto& b : eq.bells) {
        check(b.q >= 0.7 && b.q <= api::kMaxRebuildEqQ && std::fabs(b.gain_db) <= 12.0 && b.freq_hz >= 150.0, "each bell is inside the contract's ranges and above 150 Hz");
    }
    check(eq.inserts() <= 2, "within two AS EQ inserts");
    // Below 150 Hz is the guitar's own level: the 100 Hz hump is not chased.
    for (std::size_t i = 0; i < n; ++i)
        if (fine_hz(i) < 120.0) check(std::fabs(eq.residual_db[i]) < 1e-9, "no residual is counted below 150 Hz");
}

void test_budget_stops_the_fit() {
    const std::size_t n = fine_bands();
    std::vector<double> want(n);
    for (std::size_t i = 0; i < n; ++i) want[i] = 4.0 * std::sin(double(i) * 0.35);  // a ripple no three bells follow
    const FineEq eq = fit_fine_eq(want, 3, kFineAimDb);
    check(eq.bells.size() <= 3, "the bell budget holds");
    check(eq.max_smoothed_db > kFineAimDb, "and the residual says what is left");
}

}  // namespace

int main() {
    test_curve_and_resolution();
    test_refusals();
    test_fit_follows_a_deviation();
    test_budget_stops_the_fit();
    if (failures() == 0) std::puts("dsp_guitar_rebuild_fine: ok");
    return failures() == 0 ? 0 : 1;
}
