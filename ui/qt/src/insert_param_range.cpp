// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_param_range.h"

#include <algorithm>
#include <string>

namespace sonora::ui {

namespace {

// plugins/native/channel/src/eq_design.h: type_gain(), type_q().
constexpr float kTypeAGainDb = 15.0f;
constexpr float kTypeAQ = 2.5f;

const api::PluginParam* find(const api::PluginInfo& plugin, const char* key) {
    const auto it = std::find_if(plugin.params.begin(), plugin.params.end(),
                                 [key](const api::PluginParam& p) { return p.key == key; });
    return it != plugin.params.end() ? &*it : nullptr;
}

bool band_control(const std::string& key, const char* what) {
    for (const char* band : {"hf_", "hmf_", "lmf_", "lf_"})
        if (key == std::string(band) + what) return true;
    return false;
}

}  // namespace

ParamInUse param_in_use(const InsertController& ctl, model::Id insert, const api::PluginInfo& plugin,
                        const api::PluginParam& p) {
    ParamInUse u{p, ctl.value(insert, p), false};
    const bool gain = band_control(p.key, "gain"), q = band_control(p.key, "q");
    // A VST3 value is normalised and reads in per cent of the travel.
    if ((!gain && !q) || plugin.format == api::PluginFormat::Vst3) return u;
    // The filters' feed switch tells AS Channel from other units.
    const api::PluginParam* type = find(plugin, "eq_type");
    if (type == nullptr || find(plugin, "filter_pos") == nullptr) return u;
    if (param_step(*type, ctl.value(insert, *type)) != 0) return u;
    u.param.max = std::min(p.max, gain ? kTypeAGainDb : kTypeAQ);
    if (gain) u.param.min = std::max(p.min, -kTypeAGainDb);
    u.value = std::clamp(u.value, u.param.min, u.param.max);
    u.narrowed = true;
    return u;
}

}  // namespace sonora::ui
