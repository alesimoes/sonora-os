// SPDX-License-Identifier: GPL-3.0-or-later
//
// The profiles against something outside themselves, reproducibly and with
// no third-party audio or data set.
//
// Master profiles. The source is published figures only: P. D. Pestana,
// Z. Ma, J. D. Reiss, A. Barbosa and D. A. A. Black, "Spectral
// characteristics of popular commercial recordings 1950-2010", AES 135th
// Convention, 2013, paper 8960. Used: Table 2's spectral slope per genre
// (the log-log regression of the average magnitude spectrum between 100 Hz
// and 10 kHz) and the conclusion's "around 5 dB per octave between 100 and
// 4000 Hz, becoming gradually steeper with higher frequencies, and a severe
// low-cut around 60 Hz". Six numbers and one sentence, cited; no figure,
// text or data of the paper is in the tree.
//   1. each master profile's target regresses to its genre's published
//      slope, and the Balanced one shows the 5 dB/octave and the steeper top;
//   2. pink noise filtered HERE to that contour (from a formula of the
//      published numbers, not from the profile's data points) goes through
//      the Finisher untouched: no band moved by more than its noise, no
//      air. This catches a data file or an interpolation that drifts from
//      the published numbers; it cannot catch a wrong reading of the paper;
//   3. the same noise made 3 dB/octave duller reads as muffled and is
//      opened; plain pink noise, brighter than any published contour, reads
//      as bright and gets no air.
// Track profiles. No published per-instrument envelope was verified, so
// their curves stay "ours" and only a physical fact is held:
//   4. each profile's band limits contain the instrument's fundamentals
//      (equal temperament, A4 = 440 Hz).
// What this cannot say: whether a mix steered to these targets SOUNDS
// right. That is a listening judgement (docs/user/finisher.md, "Limits").
#include <cmath>
#include <cstdio>
#include <string>

#include "check.h"
#include "fin_signals.h"
#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/fir_applier.h"

using namespace fin_test;

namespace {

constexpr double kPinkDbPerOct = 3.0103;  // 10 log10(2): pink noise's magnitude slope
constexpr double kDbPerOct = 6.0206;      // a log-log slope of -1

struct Published {
    const char* profile;
    const char* genre;
    double slope;  // Table 2, "Spectral Slope"
};
const Published kTable2[] = {{"balanced", "Pop", -0.9433},     {"warm", "Soul", -1.0303},
                             {"bright", "Disco", -0.8042},     {"acoustic", "Folk", -1.1824},
                             {"electronic", "Elect.", -0.7461}, {"rock", "Rock", -0.9793}};

double re_pink(double published_slope) { return kDbPerOct * published_slope + kPinkDbPerOct; }

// Least-squares slope (dB per octave) of a profile's target over the band
// centres in [lo, hi].
double regression(const fin::BandArray& target, double lo, double hi) {
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    int n = 0;
    for (std::uint32_t b = 0; b < fin::kBands; ++b) {
        if (hz[b] < lo || hz[b] > hi) continue;
        const double x = std::log2(hz[b]);
        sx += x;
        sy += target[b];
        sxx += x * x;
        sxy += x * target[b];
        ++n;
    }
    return (n * sxy - sx * sy) / (n * sxx - sx * sx);
}

int test_published_slopes() {
    const auto& set = fin::factory_profiles(fin::Variant::Master);
    for (const Published& p : kTable2) {
        const fin::Profile* profile = fin::find_profile(set, p.profile);
        CHECK(profile != nullptr);
        const double got = regression(profile->rt.target_db, 100.0, 10000.0);
        std::printf("%-10s (%s): published %.2f dB/oct re pink, the profile's target %.2f\n", p.profile, p.genre,
                    re_pink(p.slope), got);
        CHECK_LE(std::fabs(got - re_pink(p.slope)), 0.3, "profile slope against the published one");
        CHECK(profile->source.find("Pestana") != std::string::npos);
        CHECK(profile->source.find(p.genre) != std::string::npos);
    }
    const fin::Profile* balanced = fin::find_profile(set, "balanced");
    const double mid = regression(balanced->rt.target_db, 100.0, 4000.0) - kPinkDbPerOct;
    const double top = regression(balanced->rt.target_db, 4000.0, 16000.0) - kPinkDbPerOct;
    std::printf("balanced, as a magnitude spectrum: %.1f dB/oct from 100 Hz to 4 kHz, %.1f dB/oct above\n", mid, top);
    CHECK(std::fabs(mid + 5.0) < 0.7);  // "around 5 dB per octave between 100 and 4000 Hz"
    CHECK(top < mid - 1.5);             // "becoming gradually steeper with higher frequencies"
    // "a severe low-cut around 60 Hz": the 40 Hz band is well under 100 Hz's.
    CHECK(balanced->rt.target_db[band_near(40.0)] < balanced->rt.target_db[band_near(100.0)] - 8.0);
    return 0;
}

// The published contour at a frequency, dB re pink noise, 0 at 100 Hz:
// `below` dB/octave from 100 Hz to 4 kHz, `above` beyond, and under 80 Hz a
// 12 dB/octave low cut ("a severe low-cut around 60 Hz").
double contour_db(double hz, double below, double above) {
    if (hz < 80.0) return 12.0 * std::log2(hz / 80.0);
    if (hz <= 100.0) return 0.0;
    if (hz <= 4000.0) return below * std::log2(hz / 100.0);
    return below * std::log2(40.0) + above * std::log2(hz / 4000.0);
}

// Pink noise filtered to that contour by a 512-tap linear-phase FIR (Tonal
// Trim's applier, used here only as a filter): the contour comes from the
// formula above, not from the profile's data points.
Stereo contour_noise(double seconds, double below, double above) {
    constexpr std::uint32_t kHop = 128, kTaps = 512, kConv = 1024;
    Stereo x = pink_ms(seconds, -12.0);
    sonora::tonaltrim::FirApplier fir;
    if (!fir.prepare(kFs, kTaps, kConv, kHop)) return x;
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    fin::BandArray db{};
    for (std::uint32_t b = 0; b < fin::kBands; ++b) db[b] = contour_db(hz[b], below, above);
    fir.set_gains(0, db);
    fir.commit();
    for (std::vector<float>* ch : {&x.l, &x.r}) {
        std::vector<double> history(kConv, 0.0), out(kHop);
        for (std::size_t at = 0; at + kHop <= ch->size(); at += kHop) {
            std::copy(history.begin() + kHop, history.end(), history.begin());
            for (std::uint32_t i = 0; i < kHop; ++i) history[kConv - kHop + i] = (*ch)[at + i];
            fir.apply(0, history.data(), out.data());
            for (std::uint32_t i = 0; i < kHop; ++i) (*ch)[at + i] = static_cast<float>(out[i]);
        }
    }
    return x;
}

struct Outcome {
    double worst = 0.0, mean = 0.0, open = 0.0, air = 0.0;
};

int run_balanced(const Stereo& x, Outcome& o, double range_db = 6.0) {
    const fin::Profile* balanced = fin::find_profile(fin::factory_profiles(fin::Variant::Master), "balanced");
    CHECK(balanced != nullptr);
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    fin::Params p = quiet_params();
    p.depth = 1.0;
    p.range_db = range_db;
    p.open = 1.0;
    p.profile = balanced->rt;
    p.profile.dynamics.threshold_db = 24.0;  // the compressor is not what is measured
    core.set_params(p);
    Stereo y;
    run(core, x, y);
    int n = 0;
    for (std::uint32_t b = 0; b < fin::kBands; ++b) {
        if (core.centres()[b] < 100.0 || core.centres()[b] > balanced->rt.high_hz) continue;
        const double g = std::fabs(core.decider().gains()[b]);
        o.worst = std::fmax(o.worst, g);
        o.mean += g;
        ++n;
    }
    o.mean /= n;
    o.open = core.air().open_db();
    o.air = core.air().air_db();
    return 0;
}

int test_published_contour_is_left_alone() {
    const double s = re_pink(-0.9433);  // Pop
    // The same split as the profile generator's: shallower below 4 kHz,
    // steeper above, regressing to the published slope.
    const double below = s + 0.26, above = s - 2.54;
    const double seconds = quick() ? 12.0 : 24.0;
    Outcome o;
    CHECK(run_balanced(contour_noise(seconds, below, above), o) == 0);
    std::printf("noise with the published pop contour: mean |gain| %.2f dB, worst band %.2f dB, openness %.1f dB, "
                "air %.2f dB\n",
                o.mean, o.worst, o.open, o.air);
    CHECK_LE(o.mean, 1.0, "published contour: mean |gain| from 100 Hz up");
    CHECK_LE(o.worst, 2.5, "published contour: worst band");
    CHECK_LE(std::fabs(o.open), 2.0, "published contour: openness");
    CHECK(o.air == 0.0);

    // At Range 6 dB the spectral corrector alone covers this deficit (measured:
    // openness -6.9 dB, air 0), which is the design: air is for what the Range
    // leaves. At Range 2 dB it leaves most of it.
    Outcome dull;
    CHECK(run_balanced(contour_noise(seconds, below - 1.5, above - 3.0), dull, 2.0) == 0);
    std::printf("the same, duller (1.5 dB/oct to 4 kHz, 3 dB/oct above), Range 2 dB: openness %.1f dB, air %.2f dB\n", dull.open,
                dull.air);
    CHECK(dull.open < -3.0);
    CHECK(dull.air > 0.3);

    Outcome pink;
    CHECK(run_balanced(pink_ms(seconds, -12.0), pink) == 0);
    std::printf("plain pink noise: openness %.1f dB, air %.2f dB\n", pink.open, pink.air);
    CHECK(pink.open > 3.0);
    CHECK(pink.air == 0.0);
    return 0;
}

// Fundamentals in equal temperament, A4 = 440 Hz: E1 41.2, E2 82.4, G3 196,
// C2 65.4, A0 27.5, C6 1046.5, E6 1318.5, G4 392, C8 4186, E7 2637 Hz. A kick
// drum's fundamental is tuned near 50-60 Hz.
int test_track_limits_hold_the_fundamentals() {
    struct Range {
        const char* profile;
        double lo, hi;
    };
    const Range ranges[] = {{"vocal", 82.4, 1046.5},          {"guitar_electric", 82.4, 1318.5},
                            {"guitar_acoustic", 82.4, 1318.5}, {"bass", 41.2, 392.0},
                            {"drums", 50.0, 400.0},            {"keys", 27.5, 4186.0},
                            {"strings", 65.4, 2637.0}};
    const auto& set = fin::factory_profiles(fin::Variant::Track);
    CHECK(set.size() == sizeof(ranges) / sizeof(ranges[0]));
    for (const Range& r : ranges) {
        const fin::Profile* p = fin::find_profile(set, r.profile);
        CHECK(p != nullptr);
        // The analysis has no band under 30 Hz: a limit there is "from the bottom".
        CHECK(p->rt.low_hz <= std::fmax(r.lo, sonora::tonaltrim::kLowestCentreHz));
        CHECK(p->rt.high_hz >= 2.0 * r.hi);  // at least the first overtone of the top note
        CHECK(p->source.find("Ours") == 0);  // and it says where its curve comes from
    }
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_published_slopes();
    r = r != 0 ? r : test_published_contour_is_left_alone();
    r = r != 0 ? r : test_track_limits_hold_the_fundamentals();
    if (r == 0) std::printf("test_native_finisher_profile_validation: pass\n");
    return r;
}
