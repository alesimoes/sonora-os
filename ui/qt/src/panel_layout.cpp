// SPDX-License-Identifier: GPL-3.0-or-later
#include "panel_layout.h"

#include <algorithm>

namespace sonora::ui {

namespace {

// Characters, not bytes: a label with an accent is one.
std::size_t characters(const std::string& s) {
    return static_cast<std::size_t>(std::count_if(s.begin(), s.end(), [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    }));
}

}  // namespace

ChoiceStyle choose_choice_style(const std::vector<std::string>& labels, int steps) {
    const int count = std::max(steps, static_cast<int>(labels.size()));
    if (count > kMaxSegments) return ChoiceStyle::Dropdown;
    std::size_t total = 0;
    for (const std::string& each : labels) total += characters(each);
    return total <= static_cast<std::size_t>(kMaxSegmentChars) ? ChoiceStyle::Segmented : ChoiceStyle::Dropdown;
}

const char* choice_style_name(ChoiceStyle style) {
    return style == ChoiceStyle::Segmented ? "segmented" : "dropdown";
}

int clamp_panel_width(int requested) { return std::clamp(requested, kPanelMinWidth, kPanelMaxWidth); }

bool MemoryPanelSettings::collapsed(const std::string& kind, const std::string& section) const {
    const auto it = collapsed_.find({kind, section});
    return it != collapsed_.end() && it->second;
}

void MemoryPanelSettings::set_collapsed(const std::string& kind, const std::string& section, bool collapsed) {
    collapsed_[{kind, section}] = collapsed;
}

}  // namespace sonora::ui
