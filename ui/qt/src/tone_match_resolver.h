// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plugin of a Tone Match Apply (the chain's steps and the neural fit's
// one insert), from the engine's catalog, by the id the native plugins carry
// (the same urn the mix planner writes). Shared by the two controllers.
#pragma once

#include <string>

#include "insert_controller.h"
#include "sonora/ui_tone_match/tone_match_apply.h"
#include "sonora/ui_tone_match/tone_match_chain.h"

namespace sonora::ui {

class TonePluginResolver final : public ui_tone_match::PluginResolver {
public:
    explicit TonePluginResolver(const InsertController& c) : c_(c) {}
    bool resolve(const std::string& plugin_id, ui_tone_match::ResolvedPlugin& out, std::string& why) override {
        if (c_.find_plugin_by_id("urn:sonora:native:" + plugin_id, out.ref, out.param_keys)) return true;
        why = "The " + ui_tone_match::step_plugin_name(plugin_id) + " plugin is not installed here; nothing was applied.";
        return false;
    }

private:
    const InsertController& c_;
};

}  // namespace sonora::ui
