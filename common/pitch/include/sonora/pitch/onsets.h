// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the notes of a reference track begin (ADR-0398 section 4), so sung
// notes can be offered a place on them: the rises of the level of the
// differenced signal, which a consonant, a pick and a drum hit all make.
// Offline, allocates.
#pragma once

#include <cstdint>
#include <vector>

namespace sonora::pitch {

// Sample positions, increasing, at least 80 ms apart; empty for silence.
std::vector<uint64_t> find_onsets(const std::vector<float>& mono, uint32_t rate);

}  // namespace sonora::pitch
