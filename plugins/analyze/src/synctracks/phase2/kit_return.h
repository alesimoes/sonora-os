// SPDX-License-Identifier: GPL-3.0-or-later
//
// Return points for the followers of a moved kit (ADR-0353 "Kit gestures"
// decision 8). The copy rule (4.2c rule 2) flags a part locked to the kit as
// its bleed, so after a moved piece such a follower had no note to come back
// on and stayed moved over kit hits that never moved. A flagged onset still
// never starts a move; at an unmoved kit gesture it may end one.
#pragma once

#include <functional>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/fit.h"
#include "synctracks/joins.h"
#include "synctracks/phase2/kit_types.h"

namespace sonora::analyze::synctracks {

struct KitReturns {
    std::vector<double> attacks;        // earliest attack of each unmoved kit gesture, source frames, sorted
    std::function<SyncUnit()> control;  // the follower as it is without Phase 2; asked only when needed
};

// The unmoved gestures of a plan that moved something; empty otherwise.
std::vector<double> kit_still_attacks(const KitInput& in, const KitPlan& plan);

struct FollowerEdit {
    std::vector<Piece>& pieces;
    std::vector<JoinPlan>& joins;       // pieces.size() - 1
    std::vector<std::int64_t>& slack;   // per piece (7.4)
};

// For each onset of `all` flagged by the copy rule (`copies`: their peaks)
// within 5 ms of an unmoved gesture, while the follower is on a moved piece:
// from there it takes the control's shift, joined wholly before the onset
// (5 ms of fade, down to 2; else the next such onset is tried). A later note
// of the same piece that was matched takes the piece's shift back.
void kit_return_points(const Members& audio, const std::vector<Onset>& all, const std::vector<double>& copies,
                       const std::vector<Match>& matches, const KitReturns& returns, double rate, Gate gate,
                       FollowerEdit edit);

}  // namespace sonora::analyze::synctracks
