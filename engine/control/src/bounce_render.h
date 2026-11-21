// SPDX-License-Identifier: GPL-3.0-or-later
// The offline render a bounce writes and the mix agent measures: a private
// Session plays the document on the calling thread (a worker's), never the
// live one, and hands each block of [range.start, range.end) to a target.
#pragma once

#include <cstddef>
#include <string>

#include "bounce_range.h"
#include "sonora/bounce.h"
#include "sonora/model/model.h"

namespace sonora::bounce_detail {

class OfflineTarget {
public:
    virtual ~OfflineTarget() = default;
    virtual bool add(const float* l, const float* r, std::size_t n, std::string& error) = 0;
};

// Plug-in inserts are not hosted here: the caller refuses a document with
// an active one first. False, with `error`, on failure or cancel.
bool render_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                    const RangePlan& range, const BounceHooks& hooks, OfflineTarget& target,
                    std::string& error);

}  // namespace sonora::bounce_detail
