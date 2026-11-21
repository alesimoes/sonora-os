// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/reference_region.h"

#include <algorithm>
#include <cstdio>

#include "sonora/analyze/tonematch_report.h"

namespace sonora::ui_tone_match {

namespace {
constexpr double kMinS = analyze::kTonematchRegionMinS;
constexpr double kMaxS = analyze::kTonematchRegionMaxS;
}  // namespace

std::string fixed1(double v) {
    char b[48];
    std::snprintf(b, sizeof b, "%.1f", v);
    return b;
}

void ReferenceRegion::load(ReferenceInfo info) {
    info_ = std::move(info);
    have_ = true;
    confirmed_ = false;
    start_ = end_ = 0.0;
    if (usable()) suggest();
}

void ReferenceRegion::clear() {
    info_ = {};
    have_ = false;
    confirmed_ = false;
    start_ = end_ = 0.0;
}

bool ReferenceRegion::usable() const { return have_ && info_.ok && info_.length_s >= kMinS; }

bool ReferenceRegion::silent() const { return usable() && confirmed_ && region_is_silent(info_, start_, end_); }

bool ReferenceRegion::suggest() {
    if (!usable()) return false;
    const double len = std::min(kSuggestSeconds, info_.length_s);
    start_ = std::min(suggest_region_start(info_, len), info_.length_s - len);
    end_ = start_ + len;
    confirmed_ = false;
    return true;
}

bool ReferenceRegion::confirm() {
    if (!usable() || end_ <= start_ || confirmed_) return false;
    confirmed_ = true;
    return true;
}

bool ReferenceRegion::drag_start(double s) {
    if (!usable()) return false;
    start_ = std::clamp(s, std::max(0.0, end_ - kMaxS), end_ - kMinS);
    confirmed_ = true;
    return true;
}

bool ReferenceRegion::drag_end(double e) {
    if (!usable()) return false;
    end_ = std::clamp(e, start_ + kMinS, std::min(start_ + kMaxS, info_.length_s));
    confirmed_ = true;
    return true;
}

std::string ReferenceRegion::text() const {
    if (!usable()) return {};
    return "Region " + fixed1(length_s()) + " s  (" + fixed1(start_) + " to " + fixed1(end_) + " s)";
}

}  // namespace sonora::ui_tone_match
