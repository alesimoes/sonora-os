// SPDX-License-Identifier: GPL-3.0-or-later
// The part of the timeline a bounce covers and the name of its file.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/bounce.h"
#include "sonora/model/model.h"

namespace sonora::bounce_detail {

std::string stem_of(const model::Snapshot& s, const api::BounceOptions& o);

// [start, end) in timeline frames; end 0 in `o` is the end of the last region.
bool range_of(const model::Snapshot& s, const api::BounceOptions& o, uint64_t& start,
              uint64_t& end, std::string& error);

}  // namespace sonora::bounce_detail
