// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whose onset is it (design: brain/research/sync-tracks-algorithm.md 4.2c).
// Bleed from other instruments shows in a unit's audio as onsets that are
// not the unit's notes. They are found by level (20 dB under the unit's own
// notes within two bars) or by timbre (6 dB under, and a rise whose octave
// spectrum is unlike the unit's whole-pass spectrum), and ignored entirely:
// not matched, not in the share's base, not cut candidates, not join guards,
// not attacks for I3. Offline; allocates.
#pragma once

#include <vector>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

// Fills each onset's `own` (the cosine of its per-band power rise with the
// unit's total power, 8 octave bands 50 Hz to 12.8 kHz). Members summed for
// a group unit. Needs `start` and `end` (shape_onsets) and `amp`.
void measure_ownership(const std::vector<const std::vector<float>*>& members, double rate, std::vector<Onset>& onsets);

// Sets `foreign` from `amp` and `own`. `window` is the half-width over which
// A_top is taken (two bars; 4 s with no tempo), in frames.
void mark_foreign(std::vector<Onset>& onsets, double window);

// The unit's own onsets: no foreign onset and no tail (a non-transient onset
// under half the strength of the onset before it, within 50 ms of it: that
// note's own decay ringing; design 4.2c).
std::vector<Onset> own_onsets(const std::vector<Onset>& onsets, double rate);

std::size_t foreign_count(const std::vector<Onset>& onsets);

}  // namespace sonora::analyze::synctracks
