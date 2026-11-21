// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_range.h"

#include <cstdio>

#include "sonora/bounce.h"

namespace sonora::bounce_detail {

namespace {

uint64_t resolved_end(const model::Snapshot& s, const api::BounceOptions& o) {
    return o.end != 0 ? o.end : static_cast<uint64_t>(bounce_extent(s));
}

// Never the colon form: not every file system takes it in a name.
std::string time_text(uint64_t frame, uint32_t rate) {
    const uint64_t ms = rate != 0 ? frame * 1000 / rate : 0;
    char text[64];
    std::snprintf(text, sizeof text, "%02llum%02llus%03llu",
                  static_cast<unsigned long long>(ms / 60000),
                  static_cast<unsigned long long>(ms / 1000 % 60),
                  static_cast<unsigned long long>(ms % 1000));
    return text;
}

}  // namespace

uint64_t roll_from(const api::BounceOptions& o) {
    return o.start > o.preroll ? o.start - o.preroll : 0;
}

bool plan_range(const model::Snapshot& s, const api::BounceOptions& o, RangePlan& out,
                std::string& error) {
    out.start = o.start;
    out.end = resolved_end(s, o);
    out.roll_from = roll_from(o);
    if (out.end <= out.start) {
        error = "there is nothing to bounce: the range is empty";
        return false;
    }
    return true;
}

std::string range_stamp(uint64_t start, uint64_t end, uint64_t resolved, uint32_t sample_rate) {
    if (start == 0 && end == 0) return std::string();
    return " " + time_text(start, sample_rate) + "-" + time_text(resolved, sample_rate);
}

std::string stem_of(const model::Snapshot& s, const api::BounceOptions& o) {
    if (!o.name.empty()) return o.name;
    return (s.settings.name.empty() ? std::string("Untitled") : s.settings.name) + " Bounce" +
           range_stamp(o.start, o.end, resolved_end(s, o), s.settings.sample_rate);
}

}  // namespace sonora::bounce_detail
