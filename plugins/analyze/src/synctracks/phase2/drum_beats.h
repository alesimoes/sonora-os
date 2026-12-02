// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2, the backbone and the beats the drummer played (design 18.1,
// 18.2): merged kick and snare hits with their ghost notes marked, the
// rough pulse, bar 1, y_k and the beat scatter s.
#pragma once

#include <utility>
#include <vector>

#include "synctracks/phase2/drum_roles.h"

namespace sonora::analyze::synctracks::phase2 {

// Hits of the kit tracks by role, merged across mics within 8 ms (earliest
// time), ghost notes marked (A_i < 0.25 of the local top), time order.
std::vector<DrumHit> backbone_hits(const std::vector<TrackRole>& roles, const std::vector<TrackHits>& tracks, double rate);

// The beat period in frames from the backbone (comb over whole multiples),
// 0 when there are too few hits. `prior_bpm` > 0 nudges near-ties.
double pulse_period(const std::vector<DrumHit>& hits, double rate, double prior_bpm);

// Bar 1: the first backbone hit after which the kit keeps playing (each of
// the next four beats has a backbone hit near it). -1 when none.
double first_bar(const std::vector<DrumHit>& hits, double period, double rate);

// y_k for k = 0.. from `bar1` on, tracking the period; marks the hits used
// (DrumHit::beat_used). Trailing beats after the last evidence are dropped.
std::vector<BeatEvidence> track_beats(std::vector<DrumHit>& hits, double bar1, double period, double rate,
                                      int beats_per_bar, double end_frame);

// s = 1.4826 * MAD(second differences) / sqrt(6), frames, floored at 1 ms.
double beat_scatter(const std::vector<BeatEvidence>& beats, double rate);

// Weighted median of values (weights > 0); values non-empty.
double weighted_median(std::vector<std::pair<double, double>> vw);

}  // namespace sonora::analyze::synctracks::phase2
