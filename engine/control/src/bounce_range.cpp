// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_range.h"

#include "sonora/bounce.h"

namespace sonora::bounce_detail {

std::string stem_of(const model::Snapshot& s, const api::BounceOptions& o) {
    if (!o.name.empty()) return o.name;
    return (s.settings.name.empty() ? std::string("Untitled") : s.settings.name) + " Bounce";
}

bool range_of(const model::Snapshot& s, const api::BounceOptions& o, uint64_t& start,
              uint64_t& end, std::string& error) {
    start = o.start;
    end = o.end != 0 ? o.end : static_cast<uint64_t>(bounce_extent(s));
    if (end <= start) {
        error = "there is nothing to bounce: the range is empty";
        return false;
    }
    return true;
}

}  // namespace sonora::bounce_detail
