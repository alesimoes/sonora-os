// SPDX-License-Identifier: GPL-3.0-or-later
//
// Kit gestures (ADR-0353 "Kit gestures: near-coincident hits move as one"):
// a kick and a hat a few milliseconds apart are one stroke on every mic. The
// pooled picker keeps one onset per 30 ms of the summed flux, so the other
// drum's attack is read again from each mic around each pooled onset; the
// hits of one gesture then move by their anchor's shift, joined before the
// earliest attack.
#pragma once

#include <cstddef>
#include <vector>

#include "synctracks/matching.h"
#include "synctracks/phase2/kit_types.h"

namespace sonora::analyze::synctracks {

// The picker's own merge span (onsets.cpp kPeakSeconds), so the two stages
// agree about what one event is.
constexpr double kGestureSeconds = 0.030;

struct KitEvents {
    std::vector<Onset> onsets;  // the pooled onsets and the hidden attacks, time-ordered
    std::vector<char> hidden;   // per onset: 1 when the pooled picker had merged it away
};

// Reads each mic's own flux in [peak - 30 ms, peak + 5 ms] of every pooled
// onset only (not a second pass over the song) and adds the attacks no
// onset stands for. Mic roles are not known before the drum analysis, so
// every mic is read: a cymbal mic's attack is the pooled one.
KitEvents kit_gesture_onsets(const Members& mics, double rate, const std::vector<Onset>& pooled);

// Groups the onsets left to right into gestures, each within 30 ms of its
// first attack (never chained), never two hits of one drum; returns those
// holding a hit, each with its anchor.
std::vector<KitGesture> kit_gestures(const KitInput& in, double rate);

// The hit that decides the gesture's shift: kick before snare, a ghost
// never. kNoHit when none can. Toms and cymbals are not KitHits (the
// planner moves the backbone only), so a gesture of those alone stays.
std::size_t kit_anchor(const KitInput& in, const std::vector<std::size_t>& hits);

// The gesture holding onset `onset`, or null (none, or no gestures at all).
const KitGesture* kit_gesture_at(const KitInput& in, std::size_t onset);

bool kit_same_gesture(const KitInput& in, std::size_t hit_a, std::size_t hit_b);

// Every member takes the anchor's shift, so the played offsets are kept.
void kit_gesture_follow(const KitInput& in, KitPlan& plan);

// A move dropped from one member is dropped from its whole gesture. True
// when that changed the plan.
bool kit_gesture_settle(const KitInput& in, KitPlan& plan);

// Where a piece starting with `hit` is cut: the gesture's first onset.
std::size_t kit_cut_onset(const KitInput& in, std::size_t hit);

// The onset a join is planned against: `onset` with the earliest attack
// start of its gesture.
Onset kit_join_onset(const KitInput& in, std::size_t onset);

// True when `hit`'s move is counted: once per gesture (hits_moved).
bool kit_counts_move(const KitInput& in, const KitPlan& plan, std::size_t hit);

// 18.7 step 2 with gestures: a moved gesture gives one target, its anchor's
// new position; elsewhere the targets are the pooled onsets, as before.
std::vector<Target> kit_gesture_targets(const KitInput& in, const KitPlan& plan);

}  // namespace sonora::analyze::synctracks
