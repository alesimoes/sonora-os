// SPDX-License-Identifier: GPL-3.0-or-later
//
// The settled Match measurement as text, for the plugin state (state_data.h):
// "match-learned 2 <count> <frames>" (the analysis frames it is the mean of:
// its weight against what is heard next), then one integer per grid point, in
// thousandths of a dB. Integers only, so that no locale's decimal comma can
// change what is written or read. Control threads: it allocates.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sonora::native::learned_text {

std::string write(const std::vector<double>& db, std::uint64_t frames);
// `text` (not empty) for a grid of `count` points. False with the reason in
// `error`; `db` and `frames` are then not to be used.
bool read(const std::string& text, std::uint32_t count, std::vector<double>& db, long& frames, std::string& error);

}  // namespace sonora::native::learned_text
