// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's "which bus" (ADR-0419): each source's part of every
// frequency, stacked for the chart, and who occupies a region. A share says
// who is there, not who caused the difference. Qt-free.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "loudness/balance_curves.h"

namespace sonora::ui {

// What the document calls a source and the palette colour it wears.
struct BalanceSourceInfo {
    std::string name;
    int colour = -1;   // -1: none
};
using BalanceSourceNamer = std::function<BalanceSourceInfo(api::BalanceSourceKind, uint64_t strip_id)>;

struct ShareSlice {
    std::string name;
    int colour = -1;
    spectral_match::Curve share{};   // 0..1
};

constexpr std::size_t kChartSources = 5;

// The kChartSources largest, largest first, then "Other" for the rest; empty
// when the span names no source.
std::vector<ShareSlice> stack_shares(const BalanceSpan& span, const BalanceSourceNamer& namer);

struct RegionOwner {
    std::string text;   // "Guitars 62%", or two of them; empty: nobody
    int colour = -1;    // the first one's
};
RegionOwner name_region(const spectral_match::Region& region, const BalanceSpan& span,
                        const BalanceSourceNamer& namer);

}  // namespace sonora::ui
