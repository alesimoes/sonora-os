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
//   T  a transient follows: 3 to 5 ms, as late as allowed
//   P  in phase (rho >= 0.7): the longest of 80/60/40/20 ms that fits
//   S  splice: 4 ms where the two sides agree in value and slope
// Every join is an S-curve, g_in = 0.5 - 0.5 * cos(pi * x) (ruling of
// 2026-12-01): equal gain like linear, but with no slope corner at the ends.
// A group unit's members share one J, L and shape; rho and the value match
// are pooled over them (7.5).
//
// Gate (7.6, M3): each join is rendered as it will play, per member, and
// measured: the level deviation (20 ms windows), the largest sample step
// and the largest second difference ("kink"), the last against the larger of
// the sides' own and K_fade = pi*D1/L + pi^2*D0/(2*L^2), what a smooth fade
// of length L must have (<= 2 for a clean S-curve join).
// Over 3 dB, 3x or kink 2.5 it is retried once with the next option, then not
// made: the caller merges the pieces and counts a skipped join.
//
// The rendered join (also the report's meaning): with a0 = at - crossfade/2
// (integer division), the incoming gain at frame t is u = clamp((t - a0) /
// crossfade, 0, 1): the S-curve gives g = 0.5 - 0.5 * cos(pi * u) and
// (1 - g, g); linear (1 - u, u) and equal power (cos, sin) of u * pi/2 are
// still measured for older reports. Before a0 only the outgoing side plays, from a0 + crossfade on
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
    double kink = 2.5;
    // Phase slack (7.4), frames: the most a corrected piece may move to meet
    // its case-S neighbours in phase; 0 means the default, 6 ms.
    double phase_slack = 0.0;
    // The splice's fade and the least room a join is made in. The kit's
    // gestures ask for 5 and 2 (ADR-0353 "Kit gestures").
    double splice_ms = 4.0;
    double min_room_ms = 3.0;
};

using Members = std::vector<std::vector<float>>;

// False when the geometry leaves no room, or no option passes the gate.
bool plan_join(const Members& members, double rate, const Onset& o, const Onset& p, std::int64_t dA, std::int64_t dB,
               JoinPlan& out, const Gate& gate = Gate{});

// The best rho of the two sides over the join's search range (4 ms fade,
// 10 ms window); -1 when the geometry leaves no room. 7.4 maximises it.
double join_rho(const Members& members, double rate, const Onset& o, const Onset& p, std::int64_t dA, std::int64_t dB);

// cap_k of 7.4: the slack, at most half the local period (from the 30 ms
// before o.start) plus one frame.
std::int64_t slack_cap(const Members& members, double rate, const Onset& o, double phase_slack);

// The measurement of 7.6 on a planned join, the worst over the members.
void measure_join(const Members& members, double rate, JoinPlan& j);

}  // namespace sonora::analyze::synctracks
