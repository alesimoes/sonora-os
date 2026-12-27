// SPDX-License-Identifier: GPL-3.0-or-later
//
// Following a take: which hits of a clip are off the reference, and by how
// much, as moves the operator accepts one by one. Nothing is snapped: a hit
// within the tolerance is on time and stays exactly where it was played, and
// so does one with nothing of the reference near it. Two hits on the same
// reference hit are a doubled hit, usually played on purpose or a false
// detection, so the further one is proposed unaccepted. Qt-free.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/elastic.h"

namespace sonora::ui {

struct FollowSettings {
    std::int64_t tolerance = 0;  // frames; closer than this is on time
    std::int64_t reach = 0;      // frames; further than this is another hit
    int strength = 100;          // 1..100: how much of the distance a move covers
};

struct TimingMove {
    std::int64_t from = 0;  // frames from the clip's start
    std::int64_t to = 0;
    bool accepted = true;
    bool doubled = false;
};

struct TimingProposals {
    std::vector<TimingMove> moves;     // ascending `from`
    std::vector<std::int64_t> kept;    // on time: pinned, so no move drags them
    std::vector<std::int64_t> alone;   // nothing near: pinned as well
    std::int64_t length = 0;           // the clip's
};

// `hits` and `reference` in frames from the clip's start, ascending; the
// reference may reach outside the clip.
TimingProposals propose_moves(const std::vector<std::int64_t>& hits,
                              const std::vector<std::int64_t>& reference, std::int64_t length,
                              const FollowSettings& settings);

// The warp markers of the accepted moves, every other hit and the clip's end
// pinned. Refused with none accepted, and where two would cross or land
// together: the operator unticks one, the panel does not choose.
bool warp_markers_of(const TimingProposals& p, std::vector<api::WarpMarker>& out, std::string& why);

}  // namespace sonora::ui
