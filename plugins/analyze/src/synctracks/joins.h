// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where two pieces of different shifts meet (design section 7; ADR-0353
// Decision 2). The join is just before the onset `o` that starts the
// incoming piece; `p` is the onset before it in the source.
//
// Geometry (7.2, M2), on the final timeline, with the crossfade
// [J - L/2, J + L/2]:
//   J + L/2 <= o.start + min(dA, dB) - 1 ms   neither side sounds the new attack in the fade
//   J - L/2 >= p.end   + max(dA, dB) + 2 ms   neither side replays the previous attack
// and J is searched no earlier than 30 ms before the attack as it sounds.
//
// Which fade (7.3), from rho, the normalised correlation of the two sides
// over the fade span (never less than 10 ms):
//   T  a transient follows: 3 to 5 ms, as late as allowed, linear when
//      rho >= 0.41 (where it holds 1 dB), else equal power
//   P  in phase (rho >= 0.7): linear, the longest of 80/60/40/20 ms that fits
//   S  splice: 4 ms linear where the two sides agree in value and slope
// A group unit's members share one J, L and shape; rho and the value match
// are pooled over them (7.5).
//
// Gate (7.6, M3): each join is rendered as it will play, per member, and
// measured: the level deviation (20 ms windows), the largest sample step
// and the largest second difference ("kink"), each against the two sides.
// Over 3 dB, 3x or 4x it is retried once with the next option, then not
// made: the caller merges the pieces and counts a skipped join.
//
// The rendered join (also the report's meaning): with a0 = at - crossfade/2
// (integer division), the incoming gain at frame t is u = clamp((t - a0) /
// crossfade, 0, 1): linear gives (1 - u, u), equal power (cos, sin) of
// u * pi/2. Before a0 only the outgoing side plays, from a0 + crossfade on
// only the incoming side.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

enum class JoinCase { transient, in_phase, splice };
const char* join_case_name(JoinCase c);

struct JoinPlan {
    SyncJoin join;
    JoinCase kase = JoinCase::splice;
    double rho = 0.0;
    double kink = 0.0;
    bool passed = false;
};

struct Gate {
    double level_db = 3.0;
    double jump = 3.0;
    double kink = 4.0;
    // Phase slack (7.4), frames: how far a join that fails the gate may move
    // the incoming piece to meet the outgoing audio in phase. 0 turns it off.
    // The applied shift is then join.right_offset, not the piece's wanted one.
    double phase_slack = 0.0;
};

using Members = std::vector<std::vector<float>>;

// False when the geometry leaves no room, or no option passes the gate,
// with or without the phase slack.
bool plan_join(const Members& members, double rate, const Onset& o, const Onset& p, std::int64_t dA, std::int64_t dB,
               JoinPlan& out, const Gate& gate = Gate{});

// The measurement of 7.6 on a planned join, the worst over the members.
void measure_join(const Members& members, double rate, JoinPlan& j);

}  // namespace sonora::analyze::synctracks
