// SPDX-License-Identifier: GPL-3.0-or-later
//
// The consistency rules of the BandTrim layout (ADR-0345), beside
// plugin_band_layout.cpp's, so the decoder and the descriptor parser agree.
#include "sonora/api/plugin_trim_layout.h"

#include <utility>

#include "sonora/api/messages.h"
#include "sonora/api/wire.h"

namespace sonora::api {

namespace {

bool has_param(const PluginInfo& p, const std::string& key) {
    for (const PluginParam& q : p.params)
        if (q.key == key) return true;
    return false;
}

bool has_meter(const PluginInfo& p, const std::string& id) {
    for (const PluginMeterInfo& m : p.meters)
        if (m.id == id) return true;
    return false;
}

bool has_curve(const PluginInfo& p, const std::string& id) {
    for (const PluginCurveInfo& c : p.curves)
        if (c.id == id) return true;
    return false;
}

std::string params_problem(const PluginInfo& p, const PluginTrimLayout& t) {
    const std::pair<const char*, const std::string*> required[] = {
        {"depth", &t.depth_param}, {"range", &t.range_param},
        {"low", &t.low_param},     {"high", &t.high_param}};
    for (const auto& [what, key] : required) {
        if (key->empty()) return std::string("no ") + what + " parameter";
        if (!has_param(p, *key)) return std::string("a ") + what + " parameter " + *key + " it does not have";
    }
    if (!t.ceiling_param.empty() && !has_param(p, t.ceiling_param)) {
        return "a ceiling parameter " + t.ceiling_param + " it does not have";
    }
    return "";
}

std::string telemetry_problem(const PluginInfo& p, const PluginTrimLayout& t) {
    const std::pair<const char*, const std::string*> curves[] = {
        {"applied", &t.applied_curve}, {"excess", &t.excess_curve}};
    for (const auto& [what, id] : curves) {
        if (id->empty()) return std::string("no ") + what + " curve";
        if (!has_curve(p, *id)) return std::string("an ") + what + " curve " + *id + " it does not publish";
    }
    // The saturation meter is optional: without it the host counts the bands
    // at Range from the applied curve (ADR-0356).
    if (!t.sat_meter.empty() && !has_meter(p, t.sat_meter)) {
        return "a saturation meter " + t.sat_meter + " it does not publish";
    }
    if (t.rms_meter.empty()) return "no trim RMS meter";
    if (!has_meter(p, t.rms_meter)) return "a trim RMS meter " + t.rms_meter + " it does not publish";
    return "";
}

}  // namespace

std::string trim_layout_problem(const PluginInfo& p) {
    const PluginTrimLayout& t = p.layout.trim;
    if (std::string why = params_problem(p, t); !why.empty()) return why;
    if (std::string why = telemetry_problem(p, t); !why.empty()) return why;
    if (t.bars < 1 || t.bars > kMaxTrimBars) return std::to_string(t.bars) + " trim bars";
    if (t.target_slot.empty() || t.target_slot.size() > wire::kMaxParamKeyBytes) {
        return "an empty or too long target slot";
    }
    return "";
}

}  // namespace sonora::api
