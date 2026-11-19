// SPDX-License-Identifier: GPL-3.0-or-later
#include "track_selection_targets.h"

#include <algorithm>

namespace sonora::ui {

std::vector<int> targets_for(const CommandContext& ctx, const std::vector<int>& selection) {
    std::vector<int> rows = selection;
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    if (!ctx.has_target()) return rows;
    if (std::binary_search(rows.begin(), rows.end(), ctx.target)) return rows;
    return {ctx.target};
}

}  // namespace sonora::ui
