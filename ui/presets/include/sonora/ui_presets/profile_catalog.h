// SPDX-License-Identifier: GPL-3.0-or-later
//
// The native plugin catalog a preset is validated against (presets::
// PluginCatalog), taken from an analyzer instrument profile: its chain
// template names the plugins and its searchable parameters give the ranges
// (ADR-0309 §3), which are the processors' own descriptor ranges. Plugins
// of the template with no searchable parameter (the cab) are known and take
// no parameter.
#pragma once

#include <string_view>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/presets/preset_validate.h"

namespace sonora::ui_presets {

class ProfilePluginCatalog : public presets::PluginCatalog {
public:
    explicit ProfilePluginCatalog(analyze::InstrumentProfile profile)
        : profile_(std::move(profile)) {}

    bool has_plugin(std::string_view id) const override { return profile_.allows_plugin(id); }

    bool param_range(std::string_view plugin_id, std::string_view param_id,
                     presets::ParamRange& out) const override {
        for (const auto& p : profile_.params) {
            if (p.plugin_id == plugin_id && p.param_id == param_id) {
                out = {static_cast<float>(p.min), static_cast<float>(p.max)};
                return true;
            }
        }
        return false;
    }

private:
    analyze::InstrumentProfile profile_;
};

}  // namespace sonora::ui_presets
