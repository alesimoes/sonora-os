// SPDX-License-Identifier: GPL-3.0-or-later
#include "range_targets.h"

namespace sonora::ui {

std::vector<int> range_targets(const Selection& sel, int track_count) {
    std::vector<int> out;
    if (!sel.picked.empty() && sel.tracks == 1 && sel.picked.front() == sel.track) {
        for (const int p : sel.picked) {
            if (p >= 0 && p < track_count) out.push_back(p);
        }
        return out;
    }
    if (sel.track < 0) return out;
    for (int i = sel.track; i < sel.track + sel.tracks && i < track_count; ++i) out.push_back(i);
    return out;
}

}  // namespace sonora::ui
