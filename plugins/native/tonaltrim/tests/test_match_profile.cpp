// SPDX-License-Identifier: GPL-3.0-or-later
//
// Match mode against what the owner's session showed (ADR-0385 amendment 2).
// There the plugin cut 160 Hz .. 6 kHz by about 5 dB and left 80 .. 160 Hz
// alone, where the track needed about 1 dB: the bounce started in a section
// with little low end, the measurement was frozen after 30 s of it, and the
// level match (mean power over the band, which the low band carries) turned
// "the lows were weak then" into "everything else is too loud".
//
//   1. The convention. A track with a loud low band that differs from its
//      target by a small per-band profile gets that profile, band by band,
//      in absolute dB: no peak normalisation, no other band or weighting
//      than the script's mean power over the grid. (This passes with and
//      without amendment 2: it rules that explanation out and keeps it out.)
//   2. Where the listening starts does not matter. Two tracks with the same
//      long-term spectrum, one starting in the section without lows and one
//      in the section with them, end with the same filter. (Fails with the
//      hold of amendment 1: each kept its own first section.)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "match_helpers.h"

using namespace sonora::tonaltrim;
using namespace mt_test;

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kPeriod = 1u << 16;

// 6 dB more below 160 Hz than the pink rest: the low band carries the power.
double loud_lows_db(double f) { return 6.0 / (1.0 + std::pow(f / 160.0, 8.0)); }
double with_lows(double f) { return std::pow(10.0, loud_lows_db(f) / 10.0) / f; }
double without_lows(double f) { return 1.0 / f; }

MatchParams params() {
    MatchParams p;
    p.depth = 1.0;
    p.range_db = 12.0;
    p.average_seconds = 8.0;
    p.update_seconds = 0.5;
    return p;
}

// normalise() of tools/timbre_match.py: mean power over the grid = 0 dB.
std::vector<double> normalised(std::vector<double> db) {
    double mean = 0.0;
    for (const double v : db) mean += std::pow(10.0, v / 10.0);
    const double off = 10.0 * std::log10(mean / static_cast<double>(db.size()));
    for (double& v : db) v -= off;
    return db;
}

// The seven bands and what the owner's track needed in each (target minus
// measured, both normalised), and how much each is trusted: 1 where the
// references agree, less in the top two, 0.86 on average like the real file.
constexpr double kEdges[8] = {80.0, 160.0, 320.0, 640.0, 1250.0, 2500.0, 4000.0, 6000.01};
constexpr double kNeeded[7] = {0.6, -1.0, -1.0, -1.3, -1.2, -0.5, 2.8};
constexpr double kWeight[7] = {1.0, 1.0, 1.0, 1.0, 1.0, 0.25, 0.4};

int band_of(double f) {
    for (int b = 0; b < 7; ++b)
        if (f < kEdges[b + 1]) return b;
    return 6;
}

int profile_is_applied_as_asked() {
    MatchEngine e;
    CHECK(e.prepare(kRate, 1));
    MatchParams p = params();
    e.set_params(p);
    const std::uint32_t n = e.grid_size();
    const auto& hz = e.grid_hz();
    std::vector<double> track(n), target(n), w(n);
    double w_mean = 0.0;
    for (std::uint32_t i = 0; i < n; ++i) {
        const int b = band_of(hz[i]);
        track[i] = 10.0 * std::log10(with_lows(hz[i]));
        target[i] = track[i] + kNeeded[b] + 7.0;  // 7 dB of level that must not matter
        w[i] = kWeight[b];
        w_mean += w[i] / n;
    }
    std::printf("profile: mean weight %.3f\n", w_mean);
    CHECK(w_mean > 0.84 && w_mean < 0.89);
    // What the script would apply: (target - track) x weight, both at mean power 0 dB.
    const std::vector<double> tn = normalised(target), mn = normalised(track);
    e.set_target(target.data(), w.data());

    const std::vector<float> probe = shaped_multisine(kPeriod, kRate, with_lows, 1.0, 5);
    // 14 s: past the 11 s from which the tonal guard is off (on a short
    // measurement it reads the step at 160 Hz as a note and flattens it).
    run_mono(e, shaped_multisine(kPeriod, kRate, with_lows, 0.1 / rms_of(probe), 5), 14.0, 480);
    p.update_seconds = 30.0;  // no design lands while the impulse is measured
    e.set_params(p);
    const std::vector<double> got = realised_db(e, hz);

    double want_band[7] = {}, got_band[7] = {};
    int count[7] = {};
    for (std::uint32_t i = 0; i < n; ++i) {
        const int b = band_of(hz[i]);
        want_band[b] += (tn[i] - mn[i]) * w[i];
        got_band[b] += got[i];
        ++count[b];
    }
    double worst = 0.0;
    for (int b = 0; b < 7; ++b) {
        want_band[b] /= count[b];
        got_band[b] /= count[b];
        worst = std::max(worst, std::fabs(got_band[b] - want_band[b]));
        std::printf("profile: %5.0f - %5.0f Hz  asked %+.2f dB (needed %+.2f x weight %.2f), realised %+.2f dB\n", kEdges[b],
                    kEdges[b + 1], want_band[b], kNeeded[b], kWeight[b], got_band[b]);
    }
    // The test is the owner's pattern: the lows are asked up against the mids.
    CHECK(want_band[0] - want_band[3] > 1.5);
    CHECK_LE(worst, 0.5, "worst band: realised gain against (target - track) x weight (dB)");
    // And said outright: the mids are not pushed down against the lows.
    CHECK_LE(std::fabs((got_band[0] - got_band[3]) - (want_band[0] - want_band[3])), 0.5,
             "lows against mids, realised less asked (dB)");
    return 0;
}

double worst_difference(const std::vector<double>& a, const std::vector<double>& b) {
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(a[i] - b[i]));
    return worst;
}

int start_does_not_matter() {
    // The same level relation in both tracks: one scale for both sections.
    const double scale = 0.1 / rms_of(shaped_multisine(kPeriod, kRate, with_lows, 1.0, 7));
    const std::vector<float> lows = shaped_multisine(kPeriod, kRate, with_lows, scale, 7);
    const std::vector<float> none = shaped_multisine(kPeriod, kRate, without_lows, scale, 8);
    MatchEngine first_none, first_lows;
    CHECK(first_none.prepare(kRate, 1) && first_lows.prepare(kRate, 1));
    first_none.set_params(params());
    first_lows.set_params(params());
    const std::uint32_t n = first_none.grid_size();
    const auto& hz = first_none.grid_hz();
    // The target: the long-run mean of the two sections, tilted 1 dB per octave.
    std::vector<double> longrun(n), target(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        longrun[i] = 10.0 * std::log10(0.5 * (with_lows(hz[i]) + without_lows(hz[i])));
        target[i] = longrun[i] - std::log2(hz[i] / 700.0);
    }
    first_none.set_target(target.data(), nullptr);
    first_lows.set_target(target.data(), nullptr);

    // 10 s sections, four of them: the same 20 s of each in both tracks.
    run_mono(first_none, none, 10.0, 480);
    run_mono(first_lows, lows, 10.0, 480);
    const double early = worst_difference(first_none.applied_db(), first_lows.applied_db());
    std::printf("start: after the first section the two filters differ by up to %.2f dB\n", early);
    CHECK(first_none.designs() > 0 && first_lows.designs() > 0);
    CHECK(early > 2.0);  // the sections do differ: each filter is its own section's so far
    for (int section = 1; section < 4; ++section) {
        const bool swap = section % 2 == 1;
        run_mono(first_none, swap ? lows : none, 10.0, 480);
        run_mono(first_lows, swap ? none : lows, 10.0, 480);
    }
    const double late = worst_difference(first_none.applied_db(), first_lows.applied_db());
    // And both are the long-run answer: target minus the mean of the sections.
    const std::vector<double> tn = normalised(target), mn = normalised(longrun);
    double off_mean = 0.0, off_worst = 0.0;
    for (std::uint32_t i = 0; i < n; ++i) {
        const double d = std::fabs(first_none.applied_db()[i] - (tn[i] - mn[i]));
        off_mean += d / n;
        off_worst = std::max(off_worst, d);
    }
    std::printf("start: after 40 s they differ by up to %.2f dB; against the long-run answer mean %.2f dB, worst %.2f dB\n",
                late, off_mean, off_worst);
    CHECK_LE(late, 1.0, "two starts, same long-term spectrum: worst difference between the filters (dB)");
    CHECK_LE(off_mean, 0.5, "the filter against the long-run answer, mean (dB)");
    return 0;
}

}  // namespace

int main() {
    int r = profile_is_applied_as_asked();
    r = r != 0 ? r : start_does_not_matter();
    if (r == 0) std::printf("test_native_tonaltrim_match_profile: pass\n");
    return r;
}
