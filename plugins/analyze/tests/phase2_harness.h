// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running the Phase 2 analysis on the drummer of drum_kit_synth.h and
// comparing it with the truth.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "drum_kit_synth.h"
#include "sync_harness.h"
#include "synctracks/phase2/phase2_types.h"

namespace phase2_test {

using namespace drum_synth;
using namespace sonora::analyze::synctracks::phase2;
using sync_test::g_failures;

// 32 bars at 110 bpm unless said: about 70 s (validation, Phase 2).
inline std::vector<double> steady_beats(double bpm, int bars = 32) {
    return curve_beats(bars * 4 + 1, [bpm](int) { return bpm; });
}

// Track ids follow Drum + 1; names are neutral so roles come from timbre.
inline std::vector<DrumTrackInput> inputs_of(KitTracks&& k) {
    std::vector<DrumTrackInput> in;
    for (int d = 0; d < kDrums; ++d) {
        if (k.tracks[std::size_t(d)].empty()) continue;
        DrumTrackInput t;
        t.id = std::uint64_t(d + 1);
        t.name = "Audio " + std::to_string(d + 1);
        t.audio = std::move(k.tracks[std::size_t(d)]);
        in.push_back(std::move(t));
    }
    return in;
}

inline DrumAnalysis analyse(const std::vector<DrumTrackInput>& in, std::vector<std::uint64_t> kit = {}, int bar1_shift = 0) {
    sonora::analyze::synctracks::SyncSettings sync;
    Phase2Settings set;
    set.rate = kRate;
    set.kit_ids = std::move(kit);
    set.bar1_shift = bar1_shift;
    return analyze_drums(in, sync, set, {});
}

// The kick-and-snare song of a scenario, rendered and analysed.
inline DrumAnalysis analyse_song(const Song& s, std::uint64_t seed) {
    return analyse(inputs_of(render_kit(s, seed, {kKick, kSnare})));
}

// The detector's own lag: the median of (hit - its note's sounding time)
// over matched backbone hits. Every mic shares it; the grid is judged
// against the truth after removing it.
inline double detector_lag(const DrumAnalysis& a, const Song& s) {
    std::vector<double> d;
    for (const DrumHit& h : a.hits) {
        if (h.ghost || h.secondary) continue;
        double best = 1e18;
        for (const DrumNote& n : s.notes)
            if ((n.drum == kKick || n.drum == kSnare) && std::fabs(h.t - n.time) < std::fabs(best)) best = h.t - n.time;
        if (std::fabs(best) < 0.010 * kRate) d.push_back(best);
    }
    if (d.empty()) return 0.0;
    std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
    return d[d.size() / 2];
}

// The largest |grid - truth| over beats [k0, k1), lag removed, ms.
inline double grid_error_ms(const DrumAnalysis& a, const Song& s, int k0, int k1) {
    const double lag = detector_lag(a, s);
    double worst = 0.0;
    for (int k = std::max(0, k0); k < k1 && k < a.grid.beats && k + 1 < int(s.beats.size()); ++k)
        worst = std::max(worst, std::fabs(a.grid.at(k) - lag - s.beats[std::size_t(k)]));
    return 1000.0 * worst / kRate;
}

inline void print_windows(const DrumAnalysis& a) {
    for (const auto& w : a.windows)
        std::printf("      bars %d-%d: %.3f bpm, confidence %.2f, hits %d%s\n", w.bar_first, w.bar_last, w.bpm, w.confidence,
                    w.hits, w.is_break ? " (break)" : "");
}

// The grid has no jump: at every knot both neighbours' beat spacings are
// their own window's period to the frame.
inline bool continuous(const DrumAnalysis& a) {
    for (std::size_t j = 0; j + 1 < a.windows.size(); ++j) {
        const int k = a.windows[j].k_last;
        const double before = a.grid.at(k) - a.grid.at(k - 1), after = a.grid.at(k + 1) - a.grid.at(k);
        if (std::fabs(before - a.windows[j].period) > 1.0 || std::fabs(after - a.windows[j + 1].period) > 1.0) return false;
    }
    return true;
}

}  // namespace phase2_test
