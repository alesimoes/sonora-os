// SPDX-License-Identifier: GPL-3.0-or-later
#include "missing_hatch.h"

#include <algorithm>

#include "theme.h"

namespace sonora::ui {

namespace {
constexpr double kStripeEvery = 8.0;
constexpr double kStripeWidth = 2.0;
constexpr uint32_t kStripe = 0x8ce8b04b;  // theme::kCaution at 55 %
}  // namespace

bool region_is_missing(const model::Region& r, const std::set<model::Id>* missing) {
    if (missing == nullptr || missing->empty()) return false;
    return std::any_of(r.channels.begin(), r.channels.end(),
                       [&](const model::SourceRef& c) { return missing->count(c.source) != 0; });
}

void draw_missing_hatch(double cx0, double cx1, double y, double h, double band, double name_w,
                        Scene& out) {
    if (cx1 <= cx0 || h <= 0) return;
    // Anchored to the clip's visible edge, not to the timeline, so the
    // pattern does not crawl while the view scrolls a pixel.
    for (double x = cx0; x < cx1; x += kStripeEvery) {
        const double w = std::min(kStripeWidth, cx1 - x);
        out.rects.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(w),
                             static_cast<float>(h), kStripe});
    }
    if (name_w > 0 && band > 2) {
        const double w = std::min(name_w, cx1 - cx0 - 8);
        if (w > 0) {
            out.rects.push_back({static_cast<float>(cx0 + 4), static_cast<float>(y + band / 2),
                                 static_cast<float>(w), 1.0f, theme::kText});
        }
    }
}

}  // namespace sonora::ui
