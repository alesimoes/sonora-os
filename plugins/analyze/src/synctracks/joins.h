// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where two stretches of different offsets meet (ADR-0353 Decision 2). The
// cut points come from the music, not from silence: guitars and bass have
// none.
//
//  1. The incoming onset is the strongest one between the last matched
//     onset of the outgoing stretch and the first of the incoming. An onset
//     on a beat scores higher, and one on a downbeat higher still.
//  2. The join J lies 2 to 30 ms ahead of that attack, as it will sound, so
//     the attack masks the join. Neither side may reach the attack early,
//     because that would play it twice. Within that window J maximises the
//     normalised cross-correlation of the outgoing x(t - dA) and the
//     incoming x(t - dB) over 10 ms, with a small bonus for a matching
//     zero-crossing direction, so a bass cycle meets itself in phase.
//  3. The crossfade is 3 to 10 ms before a strong transient, and 20 to 80 ms
//     on sustained material. Its shape is linear (equal gain) where the two
//     sides are in phase (NCC >= 0.7), because equal power would add 3 dB
//     there. Elsewhere it is equal power.
//  4. Each join is rendered as it will play and measured: the largest level
//     change across it, from 20 ms RMS windows against the two sides, and the
//     largest sample step relative to the steps of the material around it.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct JoinContext {
    const std::vector<float>* audio = nullptr;  // the unit, original timeline
    double rate = 0.0;
    const std::vector<Onset>* onsets = nullptr;
    const std::vector<std::int64_t>* beats = nullptr;  // may be empty
    int beats_per_bar = 4;
};

// The join between an outgoing stretch (offset dA, last matched onset at
// `gap_lo`) and an incoming one (dB, first matched onset at `gap_hi`).
// False when no onset in the gap leaves room for a clean join. The caller
// then keeps the two stretches as one.
bool plan_join(const JoinContext& c, double gap_lo, double gap_hi, std::int64_t dA, std::int64_t dB,
               SyncJoin& out);

// The measurement of item 4 on an already planned join.
void measure_join(const std::vector<float>& x, double rate, SyncJoin& j);

}  // namespace sonora::analyze::synctracks
