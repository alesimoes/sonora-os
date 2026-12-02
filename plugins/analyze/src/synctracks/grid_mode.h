// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks' grid reference and the tightness beats (ADR-0353, design
// 5.4 and 6.5): the grid's targets fitted to the reference, the beats a
// reference's tightness is measured against, and grid mode under swing.
#pragma once

#include <vector>

#include "synctracks/matching.h"
#include "synctracks/onsets.h"
#include "synctracks/tempo.h"

namespace sonora::analyze::synctracks {

// The fitted grid (5.4), click class only, at the sixteenths; else the
// tempo pass's (or the session's) beats moved onto the reference's onsets.
std::vector<Target> grid_targets(const TempoEstimate& t, const BeatGrid& g, const std::vector<Onset>& ref, double rate,
                                 double frames);

// 5.4: tightness is measured against the fitted constant grid in the click
// class, else against the tracked beats (smoothed inside `tightness`).
std::vector<double> tight_beats(const TempoEstimate& t, const BeatGrid& g, double frames);

// Grid mode under swing (5.4, 54fa0e7e2): only the on-beat positions are
// targets, so the off-beats keep their swing and ride with their pieces.
std::vector<Target> on_beat(const std::vector<Target>& t, const BeatGrid& g, double rate);

// Grid mode is straight in v1: a swung part would be straightened (6.5).
bool swung(const std::vector<Onset>& on, const std::vector<double>& beats);

}  // namespace sonora::analyze::synctracks
