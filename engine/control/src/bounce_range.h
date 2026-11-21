// SPDX-License-Identifier: GPL-3.0-or-later
// The part of the timeline a bounce covers and the name of its file
// (ADR-0302).
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/bounce.h"
#include "sonora/model/model.h"

namespace sonora::bounce_detail {

// [start, end) is what the file holds; the roll begins at `roll_from`, the
// warm-up (preroll) before `start` clamped at frame 0, played and discarded.
struct RangePlan {
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t roll_from = 0;
};

// The first frame a render of `o` plays: start - preroll, never below 0.
uint64_t roll_from(const api::BounceOptions& o);

// End 0 in `o` is the end of the last region. False, with the reason, when
// the range is empty.
bool plan_range(const model::Snapshot& s, const api::BounceOptions& o, RangePlan& out,
                std::string& error);

// " <S>-<E>" in a file-safe minutes/seconds/milliseconds form
// (" 00m12s300-00m24s800"); empty for the whole session (start and end 0).
std::string range_stamp(uint64_t start, uint64_t end, uint64_t resolved_end,
                        uint32_t sample_rate);

std::string stem_of(const model::Snapshot& s, const api::BounceOptions& o);

}  // namespace sonora::bounce_detail
