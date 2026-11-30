// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the generic Insert panel decides in C++ and not in QML (ADR-0304): how
// a choice is drawn, how wide the panel may be, and where the panel's own
// settings (its width, the sections folded shut) live. Pure, so a test needs
// no window.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace sonora::ui {

// A few short labels sit side by side as segments; anything else is a
// drop-down. Never a wrapped grid of buttons: an 18-value note list wrapped to
// three rows and overlapped its neighbours (ui.insert_panel_layout).
enum class ChoiceStyle { Segmented, Dropdown };
constexpr int kMaxSegments = 6;
constexpr int kMaxSegmentChars = 30;   // all labels together, in characters

ChoiceStyle choose_choice_style(const std::vector<std::string>& labels, int steps);
const char* choice_style_name(ChoiceStyle style);

// The panel's width, dragged by its left edge; the Theme tokens
// insertPanelMinWidth / insertPanelMaxWidth carry the same numbers to QML.
constexpr int kPanelMinWidth = 360;
constexpr int kPanelMaxWidth = 900;   // a faceplate's design width: drawn 1:1
constexpr int kPanelDefaultWidth = 456;
int clamp_panel_width(int requested);

// Remembered between runs. The Qt implementation is panel_settings_qt.h.
class PanelSettings {
public:
    virtual ~PanelSettings() = default;
    virtual int width() const = 0;   // kPanelDefaultWidth when never set
    virtual void set_width(int width) = 0;
    // A section folded shut, by plug-in kind (its catalog id) and section name.
    virtual bool collapsed(const std::string& kind, const std::string& section) const = 0;
    virtual void set_collapsed(const std::string& kind, const std::string& section, bool collapsed) = 0;
};

// The default, and what a test injects.
class MemoryPanelSettings final : public PanelSettings {
public:
    int width() const override { return width_; }
    void set_width(int width) override { width_ = width; }
    bool collapsed(const std::string& kind, const std::string& section) const override;
    void set_collapsed(const std::string& kind, const std::string& section, bool collapsed) override;

private:
    int width_ = kPanelDefaultWidth;
    std::map<std::pair<std::string, std::string>, bool> collapsed_;
};

}  // namespace sonora::ui
