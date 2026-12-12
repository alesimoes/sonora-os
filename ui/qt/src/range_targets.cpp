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

int visible_row(const ViewState& v, int from, int steps, int track_count) {
    const int dir = steps < 0 ? -1 : 1;
    int row = from;
    for (int left = steps < 0 ? -steps : steps; left > 0; --left) {
        do {
            row += dir;
        } while (row >= 0 && row < track_count && v.row_hidden(row));
        if (row < 0 || row >= track_count) return -1;
    }
    return row;
}

int visible_steps(const ViewState& v, int from, int to) {
    const int dir = to < from ? -1 : 1;
    int steps = 0;
    for (int row = from; row != to; row += dir) {
        if (!v.row_hidden(row + dir)) steps += dir;
    }
    return steps;
}

int drop_row(const ViewState& v, double y, int from, int track_count) {
    const int row = v.track_at(y);
    if (row >= 0) return row;
    if (track_count <= 0 || y < v.y_of_track(0)) return from;
    return track_count - 1;
}

}  // namespace sonora::ui
