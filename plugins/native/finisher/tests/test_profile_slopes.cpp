// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every factory profile, master and track, rendered through the core on
// audio built in the test (the audit found five of six master profiles and
// all seven track profiles never rendered with an assertion):
//   1. the profile's own contour (pink noise filtered to its target) is left
//      alone: the applied curve is flat to within `kAloneSlope` dB/octave and
//      its mean |gain| from 100 Hz up is small;
//   2. the same contour 1 dB/octave darker than the target is brightened by
//      the share the tonal corrector owns of the error (Depth 100 %, Range
//      6 dB, so no band reaches the Range): the applied curve's slope from
//      100 Hz up to 10 kHz (inside the profile's own limits) is the profile's
//      tonal weight times the tilt, within `kSlopeTol`. 0.15 dB/octave is
//      half of the closest pair of master slopes (0.3: Bright and
//      Electronic), so a profile steered to another's slope would fail;
//   3. what the FIR realises is what was decided and what the output shows:
//      the realised magnitude at 250 Hz and 4 kHz against the output's own
//      band power over the input's, within `kBandTol` (the band-pass's own
//      scatter and slope across the band).
// The level in and out of every profile through the whole processor
// (level match, true-peak ceiling) is the harness suite's
// (`sonora-dsp-measure --processor finisher` and finisher_track,
// loudness_in_out), not repeated here.
#include <cmath>
#include <cstdio>
#include <string>

#include "check.h"
#include "fin_contour.h"
#include "fin_signals.h"
#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/bands.h"

using namespace fin_test;

namespace {

constexpr double kTilt = -1.0;       // dB/octave: the source is this much darker than the target
constexpr double kSlopeTol = 0.15;   // dB/octave, Master: measured worst 0.09 (Bright)
// Track: the instrument curves span fewer octaves (100 Hz - 5..16 kHz) and the
// decider leaves a band alone while its correction is under its 0.5 dB dead
// zone (tonaltrim/config.h), which flattens the middle of a gentle tilt: four
// profiles fall 0.17-0.19 dB/octave short, three with a 30 Hz limit run up
// to 0.12 over. A Track profile steered to another's tilt is not what this
// bar is for (they have no slope target); it holds that the correction is
// the right sign and size.
constexpr double kSlopeTolTrack = 0.25;
constexpr double kAloneSlope = 0.15;
constexpr double kAloneMean = 0.7;   // dB, mean |gain| from 100 Hz up on the profile's own contour
constexpr double kBandTol = 0.75;    // dB; measured worst 0.46 (Bass, whose correction rolls off at its 5 kHz limit)
constexpr double kBandQ = 6.0;       // narrow enough that the gain does not slope across the band

struct Result {
    double slope = 0.0, mean_abs = 0.0, band_error = 0.0;
};

int render(const fin::Profile& profile, double tilt, Result& out) {
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    fin::BandArray db{};
    for (std::uint32_t b = 0; b < fin::kBands; ++b) db[b] = profile.rt.target_db[b] + tilt * std::log2(hz[b] / 1000.0);
    const double seconds = quick() ? 8.0 : 20.0;
    const Stereo x = contour_noise(seconds, db);
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, profile.scope));
    fin::Params p = quiet_params();
    p.depth = 1.0;
    p.range_db = 6.0;
    p.profile = profile.rt;
    p.profile.dynamics.threshold_db = 24.0;  // the compressor is not what is measured
    core.set_params(p);
    Stereo y;
    run(core, x, y);

    // The realised Mid curve at the band centres (what the FIR does, not
    // what the decider asked), over the bands the profile keeps.
    fin::BandArray realised{};
    double mean = 0.0;
    int n = 0;
    const double lo = std::max(100.0, profile.rt.low_hz), hi = std::min(10000.0, profile.rt.high_hz);
    for (std::uint32_t b = 0; b < fin::kBands; ++b) {
        realised[b] = tt_test::db(core.fir().magnitude_at(0, hz[b]));
        if (hz[b] >= lo && hz[b] <= hi) {
            mean += std::fabs(realised[b]);
            ++n;
        }
    }
    out.slope = regression(realised, lo, hi);
    out.mean_abs = n > 0 ? mean / n : 0.0;

    const std::size_t from = x.l.size() / 2;
    const std::vector<float> mx = mid_of(x), my = mid_of(y);
    for (double f : {250.0, 4000.0}) {
        const double measured = band_power_db(my, f, from, kBandQ) - band_power_db(mx, f, from, kBandQ);
        const double fir = tt_test::db(core.fir().magnitude_at(0, f));
        out.band_error = std::fmax(out.band_error, std::fabs(measured - fir));
    }
    return 0;
}

int test_set(fin::Variant variant, const char* name) {
    int failed = 0;
    for (const fin::Profile& p : fin::factory_profiles(variant)) {
        Result alone, tilted;
        CHECK(render(p, 0.0, alone) == 0);
        CHECK(render(p, kTilt, tilted) == 0);
        const double want = -kTilt * p.rt.tonal_weight;
        const double tol = variant == fin::Variant::Master ? kSlopeTol : kSlopeTolTrack;
        std::printf("%-6s %-16s own contour: slope %+.3f dB/oct, mean |gain| %.2f dB | %.0f dB/oct darker: slope %+.3f "
                    "(wants %+.3f), FIR vs output %.2f dB\n",
                    name, p.id.c_str(), alone.slope, alone.mean_abs, -kTilt, tilted.slope, want, tilted.band_error);
        // Every profile is printed before the verdict, so a failure shows
        // the whole set and not only the first profile it stops at.
        if (std::fabs(alone.slope) > kAloneSlope || alone.mean_abs > kAloneMean ||
            std::fabs(tilted.slope - want) > tol || tilted.band_error > kBandTol) {
            std::fprintf(stderr, "FAIL %s %s: outside the bars (slope %.2f, mean %.2f, tilted slope error %.3f, band %.2f)\n",
                         name, p.id.c_str(), kAloneSlope, kAloneMean, tol, kBandTol);
            failed = 1;
        }
    }
    return failed;
}

// The gate can fail: Balanced with its tonal weight deliberately wrong (0.4
// instead of 0.8) rendered, and judged against the right expectation, must
// miss by more than the bar.
int test_control() {
    fin::Profile wrong = *fin::find_profile(fin::factory_profiles(fin::Variant::Master), "balanced");
    const double want = -kTilt * wrong.rt.tonal_weight;
    wrong.rt.tonal_weight = 0.4;
    Result r;
    CHECK(render(wrong, kTilt, r) == 0);
    std::printf("control: Balanced with tonal weight 0.4 gives slope %+.3f, expected %+.3f: miss %.2f dB/oct (bar %.2f)\n",
                r.slope, want, std::fabs(r.slope - want), kSlopeTol);
    CHECK_LE(kSlopeTol, std::fabs(r.slope - want), "a wrong tonal weight must exceed the slope bar");
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r |= test_set(fin::Variant::Master, "Master");
    r |= test_set(fin::Variant::Track, "Track");
    r |= test_control();
    if (r == 0) std::printf("test_native_finisher_profile_slopes: pass\n");
    return r;
}
