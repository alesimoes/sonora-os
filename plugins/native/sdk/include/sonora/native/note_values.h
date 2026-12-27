// SPDX-License-Identifier: GPL-3.0-or-later
//
// The note values the tempo-synced processors offer (AS Echo, AS Tremolo), in
// quarter-note beats, shortest first; a parameter is an index into this
// table. "T" is triplet (2/3), "D" dotted (3/2).
#pragma once

#include <cstdint>

namespace sonora::native::notes {

constexpr double kNoteBeats[] = {
    1.0 / 16,  // 1/64
    1.0 / 12,  // 1/32 T
    1.0 / 8,   // 1/32
    1.0 / 6,   // 1/16 T
    3.0 / 16,  // 1/32 D
    1.0 / 4,   // 1/16
    1.0 / 3,   // 1/8 T
    3.0 / 8,   // 1/16 D
    1.0 / 2,   // 1/8
    2.0 / 3,   // 1/4 T
    3.0 / 4,   // 1/8 D
    1.0,       // 1/4
    4.0 / 3,   // 1/2 T
    3.0 / 2,   // 1/4 D
    2.0,       // 1/2
    8.0 / 3,   // 1/1 T
    3.0,       // 1/2 D
    4.0,       // 1/1
};
constexpr std::uint32_t kNoteCount = sizeof(kNoteBeats) / sizeof(kNoteBeats[0]);
inline constexpr const char* kNoteNames[kNoteCount] = {"1/64", "1/32 T", "1/32", "1/16 T", "1/32 D", "1/16",
                                                       "1/8 T", "1/16 D", "1/8", "1/4 T", "1/8 D", "1/4",
                                                       "1/2 T", "1/4 D", "1/2", "1/1 T", "1/2 D", "1/1"};
// The tempo parameters' floor, and the floor a host tempo is bounded at.
constexpr double kMinTempoBpm = 20.0;

}  // namespace sonora::native::notes
