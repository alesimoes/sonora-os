// SPDX-License-Identifier: GPL-3.0-or-later
//
// The settled Match measurement as text, for the plugin state (state_data.h):
// "match-learned 3 <count> <frames>" (the analysis frames it is the mean of:
// its weight against what is heard next), then one integer per grid point, in
// thousandths of a dB, then kMatchOutsideZones integers, the power outside the
// band against that inside it in hundred-thousandths. Tag 2, from before the outside
// was kept, is still read (outside 0). Integers only, so that no locale's
// decimal comma can change what is written or read. Control threads: it
// allocates.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/tonaltrim/match_geometry.h"

namespace sonora::native::learned_text {

struct Measurement {
    std::vector<double> db;  // one per point of the grid it was made on
    std::array<double, tonaltrim::kMatchOutsideZones> outside{};
    std::uint64_t frames = 0;
};

std::string write(const Measurement& m);
// `text` (not empty), of whatever grid: the state is read before the role that
// picks the grid is known, so its size is the caller's to compare. False with
// the reason in `error`; `m` is then not to be used.
bool read(const std::string& text, Measurement& m, std::string& error);

}  // namespace sonora::native::learned_text
