// SPDX-License-Identifier: GPL-3.0-or-later
//
// Heads of a sustained unit (kappa < kCleanKappa, sustained.h): brain/
// research/sync-tracks-guitar.md 3.1, 3.2, 3.4, 3.6 and 4. On a distorted
// guitar the log flux pulses with the chord's period, so candidates come from
//
//   - excess flux XF: each bin against the largest value it or a neighbour
//     had in the last 40 ms (the SuperFlux maximum filter, Boeck and Widmer
//     2013, taken along time as well), which a periodic signal never exceeds;
//   - pick evidence PT: the 2 to 8 kHz band of the timing frames, in dB, over
//     its own maximum 2 to 40 ms before (a maximum rides over the pitch-period
//     pulse and the hum's buzz);
//   - chroma change: the pitch-class profile 50 to 150 ms after against 50 to
//     150 ms before, for a new grip or a slurred note with no pick.
//
// A candidate becomes a head only with evidence: a pick (`attack`, timed
// on the band's rise, the first string of a strum) or a chroma change
// (`chord_change`, timed on the XF peak that fixes it when there is one,
// else with a wide sigma that keeps the fit from correcting inside it).
// Offline; allocates.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

enum HeadFlag : std::uint8_t {
    kHeadAttack = 1,       // a pick: transient for the joins (3.2), whatever the full-band level did
    kHeadChordChange = 2,  // the pitch-class set changed (3.4)
    kHeadMuted = 4,        // palm mute (3.2)
    kHeadStrum = 8,        // several strings picked within 50 ms; the head is the first (3.6)
};

struct HeadInfo {
    std::uint8_t flags = 0;
    float spread_ms = 0.0f;  // a strum's first to last string
};

// Candidates and evidence into `out` (positions and strengths; start/end at
// the soft defaults), one HeadInfo per onset. False only when cancelled.
bool guitar_heads(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                  std::vector<Onset>& out, std::vector<HeadInfo>& info);

// After refine and shape: a pick is `transient` (the 9 dB full-band rule
// fails on compressed material), a head without one keeps its wide sigma.
void apply_head_info(const std::vector<HeadInfo>& info, double rate, std::vector<Onset>& onsets);

}  // namespace sonora::analyze::synctracks
