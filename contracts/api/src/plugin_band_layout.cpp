// SPDX-License-Identifier: GPL-3.0-or-later
//
// The consistency rules of a plug-in's layout hint (ADR-0308), in one place
// so the wire decoder and the descriptor parser agree on what is sendable.
#include "sonora/api/plugin_band_layout.h"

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

bool bands_are_empty(const PluginBandLayout& l) {
    return l.count_param.empty() && l.count_base == 0 && l.crossovers.empty() &&
           l.prefixes.empty() && l.gr_meters.empty() && l.names.empty() && l.curve.empty();
}

std::string count_problem(const PluginInfo& p, const PluginBandLayout& l) {
    const std::size_t bands = l.prefixes.size();
    if (l.count_param.empty()) {
        return l.count_base == 0 ? "" : "a band count base without its parameter";
    }
    const PluginParam* q = nullptr;
    for (const PluginParam& each : p.params)
        if (each.key == l.count_param) q = &each;
    if (q == nullptr) return "a band count parameter " + l.count_param + " it does not have";
    if (q->steps < 2) return "a band count parameter " + l.count_param + " that is not a choice";
    if (l.count_base < 1 || l.count_base + q->steps - 1 > bands) {
        return "band counts " + std::to_string(l.count_base) + " .. " +
               std::to_string(l.count_base + q->steps - 1) + " over " + std::to_string(bands) +
               " bands";
    }
    return "";
}

std::string names_problem(const PluginBandLayout& l) {
    for (std::size_t i = 0; i < l.names.size(); ++i) {
        const PluginBandNames& n = l.names[i];
        if (n.count < 1 || n.count > l.prefixes.size() || n.names.size() != n.count) {
            return "band names for " + std::to_string(n.count) + " bands that do not fit";
        }
        for (std::size_t k = 0; k < i; ++k)
            if (l.names[k].count == n.count) return "band names repeated for one count";
        for (const std::string& s : n.names)
            if (s.empty() || s.size() > wire::kMaxParamSectionBytes) {
                return "a band name empty or too long";
            }
    }
    return "";
}

std::string bands_problem(const PluginInfo& p, const PluginBandLayout& l) {
    const std::size_t bands = l.prefixes.size();
    if (bands < 2 || bands > kMaxLayoutBands) return std::to_string(bands) + " bands";
    if (l.crossovers.size() != bands - 1) return "crossovers that do not match the bands";
    for (const std::string& key : l.crossovers)
        if (!has_param(p, key)) return "a crossover " + key + " it does not have";
    for (std::size_t i = 0; i < bands; ++i) {
        if (l.prefixes[i].empty() || l.prefixes[i].size() > wire::kMaxParamKeyBytes) {
            return "an empty or too long band prefix";
        }
        for (std::size_t k = 0; k < i; ++k)
            if (l.prefixes[k] == l.prefixes[i]) {
                return "the band prefix " + l.prefixes[i] + " twice";
            }
    }
    if (!l.gr_meters.empty()) {
        if (l.gr_meters.size() != bands) return "gain-reduction meters that do not match the bands";
        for (const std::string& id : l.gr_meters)
            if (!has_meter(p, id)) return "a band meter " + id + " it does not publish";
    }
    if (!l.curve.empty() && !has_curve(p, l.curve)) {
        return "a band curve " + l.curve + " it does not publish";
    }
    if (std::string why = count_problem(p, l); !why.empty()) return why;
    return names_problem(l);
}

}  // namespace

std::string band_layout_problem(const PluginInfo& p) {
    const PluginBandLayout& l = p.layout;
    std::string why;
    if (l.kind > kLastLayoutKind) why = "a kind this version does not define";
    else if (l.kind == uint32_t(PluginLayoutKind::None)) {
        why = bands_are_empty(l) && l.trim.empty() ? "" : "fields under kind none";
    }
    else if (l.kind == uint32_t(PluginLayoutKind::BandTrim)) {
        why = bands_are_empty(l) ? trim_layout_problem(p) : "band fields under kind band trim";
    }
    else if (!l.trim.empty()) why = "trim fields under kind bands";
    else why = bands_problem(p, l);
    return why.empty() ? why : p.name + " has a layout with " + why;
}

}  // namespace sonora::api
