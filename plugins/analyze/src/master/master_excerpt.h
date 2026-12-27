// SPDX-License-Identifier: GPL-3.0-or-later
//
// The part of the song the search renders (plan §1 step 1): the loudest 15 s
// by short-term loudness, so the limiter is tuned on the chorus, and the
// quietest 10 s that is still above -40 LUFS, rendered apart so the chain's
// gain reduction on quiet material (pumping) is measured on its own. A song
// no longer than the loud excerpt is its own loud excerpt and has no quiet
// one. Short-term loudness is BS.1770's 3 s window (EBU Tech 3341).
// Offline only; allocates.
#pragma once

#include <cstddef>
#include <string>

#include "sonora/analyze/master_search.h"

namespace sonora::analyze::master {

// Every candidate renders these seconds, so they are the search's cost: 15 s is
// a chorus (it was 30), and the verification hears the whole song.
constexpr double kLoudExcerptS = 15.0;
constexpr double kQuietExcerptS = 10.0;
// Quiet material below this short-term loudness is silence, not a quiet part.
constexpr double kQuietFloorLufs = -40.0;

struct Excerpt {
    StereoBuffer loud;
    StereoBuffer quiet;  // empty when the song has no quiet part to check
    std::size_t loud_start = 0;
    std::size_t quiet_start = 0;
    bool has_quiet = false;
};

bool pick_excerpt(const StereoBuffer& song, double loud_s, double quiet_s, Excerpt& out, std::string& error);

}  // namespace sonora::analyze::master
