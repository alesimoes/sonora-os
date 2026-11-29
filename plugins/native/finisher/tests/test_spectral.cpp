// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's spectral balance, on synthetic programme:
//   1. pink noise against a pink target is left alone;
//   2. a band in excess is cut, a band missing is lifted, each converges
//      and then holds still (the correction is feed-forward: no hunting);
//   3. the Range is a hard ceiling up to 6 dB (twice Tonal Trim's), on the
//      decided gains and on the FIR as realised;
//   4. every amount at 0 is the input, delayed by the latency;
//   5. nothing a host sends lifts a ceiling;
//   6. the Track variant (one summed analysis, a quarter of the decisions)
//      reaches the same correction.
#include <cmath>
#include <cstdio>
#include <limits>

#include "check.h"
#include "fin_signals.h"

using namespace fin_test;

namespace {

double seconds() { return quick() ? 10.0 : 20.0; }

fin::Params spectral_params(double range = 4.0) {
    fin::Params p = quiet_params();
    p.depth = 1.0;
    p.range_db = range;
    return p;
}

int test_pink_is_left_alone() {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    core.set_params(spectral_params());
    Stereo y;
    double worst = 0.0;
    const Stereo x = pink_ms(seconds(), -12.0);
    run(core, x, y, [&](std::size_t done) {
        if (done < x.l.size() / 2) return;
        for (double g : core.mid_gains()) worst = std::fmax(worst, std::fabs(g));
    });
    std::printf("pink against pink: largest |gain| over the second half %.2f dB\n", worst);
    CHECK_LE(worst, 1.0, "pink noise on a pink target: |gain|");
    return 0;
}

// One band shaped by `amount`; returns the settled gain there and its
// spread over the last quarter of the run.
int shaped_band(fin::Variant variant, double hz, double amount, double& gain, double& spread, double& out_move) {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, variant));
    core.set_params(spectral_params());
    Stereo x = pink_ms(seconds(), -12.0);
    shape_band(x, hz, 1.5, amount);
    Stereo y;
    Spread s;
    const std::uint32_t b = band_near(hz);
    run(core, x, y, [&](std::size_t done) {
        if (done >= x.l.size() * 3 / 4) s.add(core.mid_gains()[b]);
    });
    gain = core.mid_gains()[b];
    spread = s.width();
    const std::size_t from = x.l.size() / 2;
    // The band's level against the 1 kHz band's, output against input.
    out_move = (band_power_db(y.l, hz, from) - band_power_db(y.l, 1000.0, from)) -
               (band_power_db(x.l, hz, from) - band_power_db(x.l, 1000.0, from));
    for (double g : core.decider().gains()) CHECK_LE(std::fabs(g), 4.0 + 1e-9, "decided gain inside the range");
    return 0;
}

int test_excess_and_missing() {
    double g = 0.0, spread = 0.0, moved = 0.0;
    CHECK(shaped_band(fin::Variant::Master, 100.0, 1.0, g, spread, moved) == 0);
    std::printf("+6 dB at 100 Hz: gain %.2f dB, spread %.2f dB, output band moved %.2f dB\n", g, spread, moved);
    CHECK(g < -1.5);
    CHECK(g >= -4.0);
    CHECK_LE(spread, 0.6, "excess band: the settled gain's spread");
    CHECK(moved < -1.0);

    CHECK(shaped_band(fin::Variant::Master, 3000.0, -0.6, g, spread, moved) == 0);
    std::printf("-8 dB at 3 kHz: gain %.2f dB, spread %.2f dB, output band moved %.2f dB\n", g, spread, moved);
    CHECK(g > 1.5);
    CHECK(g <= 4.0);
    CHECK_LE(spread, 0.6, "missing band: the settled gain's spread");
    CHECK(moved > 1.0);

    CHECK(shaped_band(fin::Variant::Track, 100.0, 1.0, g, spread, moved) == 0);
    std::printf("Track, +6 dB at 100 Hz: gain %.2f dB, spread %.2f dB, output band moved %.2f dB\n", g, spread, moved);
    CHECK(g < -1.5);
    CHECK(g >= -4.0);
    CHECK_LE(spread, 0.6, "Track: the settled gain's spread");
    CHECK(moved < -1.0);
    return 0;
}

// White noise is 3 dB/octave from the target: every band wants more than
// any range gives.
int test_range_is_a_ceiling() {
    const auto n = static_cast<std::size_t>(seconds() * kFs);
    Stereo x(n);
    Rng rl(3), rr(4);
    for (std::size_t i = 0; i < n; ++i) {
        x.l[i] = static_cast<float>(0.1 * rl.white());
        x.r[i] = static_cast<float>(0.1 * rr.white());
    }
    for (double range : {6.0, 2.0}) {
        fin::FinisherCore core;
        CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
        core.set_params(spectral_params(range));
        Stereo y;
        double worst = 0.0, worst_fir = 0.0;
        run(core, x, y, [&](std::size_t) {
            for (double g : core.decider().gains()) worst = std::fmax(worst, std::fabs(g));
            for (double hz : {40.0, 100.0, 1000.0, 5000.0, 15000.0})
                worst_fir = std::fmax(worst_fir, std::fabs(tt_test::db(core.fir().magnitude_at(0, hz))));
        });
        std::printf("white noise, range %.0f dB: largest decided |gain| %.3f dB, realised %.3f dB\n", range, worst,
                    worst_fir);
        CHECK_LE(worst, range, "decided gain");
        CHECK_LE(worst_fir, range + 0.05, "realised FIR magnitude");
        // The wider range is used, not only allowed.
        if (range == 6.0) CHECK(worst > 4.5);
    }
    return 0;
}

int test_identity() {
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        fin::FinisherCore core;
        CHECK(core.prepare(kFs, 2, fin::Quality::Live, v));
        core.set_params(quiet_params());
        Stereo x = pink_ms(3.0, -6.0);
        for (float& s : x.r) s *= 0.5f;  // unbalanced, wide: nothing may react
        Stereo y;
        run(core, x, y);
        const std::size_t lat = core.latency();
        double worst = 0.0;
        for (std::size_t i = lat; i < x.l.size(); ++i) {
            worst = std::fmax(worst, std::fabs(static_cast<double>(y.l[i]) - x.l[i - lat]));
            worst = std::fmax(worst, std::fabs(static_cast<double>(y.r[i]) - x.r[i - lat]));
        }
        std::printf("%s, all amounts 0: |out - in delayed by %zu| = %.2e\n", v == fin::Variant::Track ? "Track" : "Master",
                    lat, worst);
        CHECK_LE(worst, 1e-6, "identity");
    }
    return 0;
}

int test_sanitize() {
    fin::Params p;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    p.range_db = 40.0;
    p.depth = nan;
    p.open = 7.0;
    p.profile.air_max_db = 30.0;
    p.profile.dynamics.max_gr_db = 60.0;
    p.profile.dynamics.ratio = nan;
    p.profile.target_db[3] = std::numeric_limits<double>::infinity();
    const fin::Params s = fin::sanitize(p);
    CHECK(s.range_db == fin::kMaxRangeDb);
    CHECK(s.depth == fin::Params{}.depth);
    CHECK(s.open == 1.0);
    CHECK(s.profile.air_max_db == fin::kMaxAirDb);
    CHECK(s.profile.dynamics.max_gr_db == fin::kMaxGainReductionDb);
    CHECK(std::isfinite(s.profile.dynamics.ratio));
    CHECK(s.profile.target_db[3] == 0.0);
    fin::Plan plan;
    CHECK(!fin::make_plan(kFs, 3, fin::Quality::Live, fin::Variant::Master, plan));
    CHECK(!fin::make_plan(1000.0, 2, fin::Quality::Live, fin::Variant::Master, plan));
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_pink_is_left_alone();
    r = r != 0 ? r : test_excess_and_missing();
    r = r != 0 ? r : test_range_is_a_ceiling();
    r = r != 0 ? r : test_identity();
    r = r != 0 ? r : test_sanitize();
    if (r == 0) std::printf("test_native_finisher_spectral: pass\n");
    return r;
}
