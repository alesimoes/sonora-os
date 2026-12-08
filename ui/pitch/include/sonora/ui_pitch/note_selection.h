// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which notes of the Pitch editor are selected. The primary is the one last
// pressed: the inspector shows its values where the selection's differ, and a
// Shift-click runs from it.
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace sonora::ui_pitch {

class NoteSelection {
public:
    int primary() const { return primary_; }
    std::size_t size() const { return indices_.size(); }
    // In note order.
    const std::vector<int>& indices() const { return indices_; }
    bool contains(int i) const { return std::binary_search(indices_.begin(), indices_.end(), i); }

    void clear() {
        indices_.clear();
        primary_ = -1;
    }
    void only(int i) {
        clear();
        if (i >= 0) add(i);
    }
    // Adds `i` and makes it the primary.
    void add(int i) {
        include(i);
        primary_ = i;
    }
    void toggle(int i) {
        if (!contains(i)) {
            add(i);
            return;
        }
        indices_.erase(std::lower_bound(indices_.begin(), indices_.end(), i));
        if (primary_ == i) primary_ = indices_.empty() ? -1 : indices_.front();
    }
    // Everything from the primary to `i`; the primary stays, so the next
    // Shift-click runs from the same place.
    void extend(int i) {
        if (primary_ < 0) {
            add(i);
            return;
        }
        for (int k = std::min(primary_, i); k <= std::max(primary_, i); ++k) include(k);
    }
    void include(int i) {
        const auto at = std::lower_bound(indices_.begin(), indices_.end(), i);
        if (at == indices_.end() || *at != i) indices_.insert(at, i);
        if (primary_ < 0) primary_ = i;
    }

private:
    std::vector<int> indices_;
    int primary_ = -1;
};

}  // namespace sonora::ui_pitch
