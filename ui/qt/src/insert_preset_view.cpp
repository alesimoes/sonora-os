// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_preset_view.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "insert_controller.h"

namespace sonora::ui {

namespace {

constexpr const char* kNativeUri = "urn:sonora:native:";
constexpr const char* kMono = "-mono";

bool in_presets(const api::PluginParam& p, const std::set<std::string>& keep) {
    return (p.flags & api::kParamPastCap) == 0 && !presets::never_in_a_preset(p.key) && keep.count(p.key) == 0;
}

// Groups together, in the order each first appears: one heading per group
// however the file lists them.
void gather_groups(std::vector<PresetRow>& rows) {
    std::map<std::string, std::size_t> order;
    for (const PresetRow& r : rows) order.emplace(r.group, order.size());
    std::stable_sort(rows.begin(), rows.end(),
                     [&](const PresetRow& a, const PresetRow& b) { return order[a.group] < order[b.group]; });
}

PresetRow row_of(const api::PluginInfo& plugin, const std::set<std::string>& keep, const ParamValues& named) {
    PresetRow row;
    for (const api::PluginParam& p : plugin.params) {
        if (!in_presets(p, keep)) continue;
        const auto it = named.find(p.key);
        row.values[p.key] = held_value(p, it == named.end() ? p.default_value : it->second);
    }
    return row;
}

bool same(const ParamValues& preset, const ParamValues& now) {
    return std::all_of(preset.begin(), preset.end(), [&](const auto& v) {
        const auto it = now.find(v.first);
        // Relative, for a value that came back through a text form.
        return it != now.end() &&
               std::fabs(it->second - v.second) <= 1e-5f * std::max(1.0f, std::fabs(v.second));
    });
}

}  // namespace

std::string preset_native(const api::PluginInfo& plugin) {
    const std::string uri = kNativeUri, mono = kMono;
    if (plugin.format != api::PluginFormat::Lv2 || plugin.id.rfind(uri, 0) != 0) return {};
    std::string native = plugin.id.substr(uri.size());
    if (native.size() > mono.size() && native.compare(native.size() - mono.size(), mono.size(), mono) == 0)
        native.resize(native.size() - mono.size());
    return presets::valid_native_name(native) ? native : std::string();
}

float held_value(const api::PluginParam& p, float v) {
    if (!std::isfinite(v)) v = p.default_value;
    v = std::clamp(v, std::min(p.min, p.max), std::max(p.min, p.max));
    const int step = param_step(p, v);
    return step < 0 ? v : param_step_value(p, step);
}

std::vector<PresetRow> preset_rows(const api::PluginInfo& plugin, const presets::ParamPresetList& list) {
    std::vector<PresetRow> rows;
    rows.push_back(row_of(plugin, list.keep, {}));
    rows.back().id = kDefaultPresetId;
    rows.back().name = "Default settings";
    for (const presets::ParamPresetEntry& e : list.entries) {
        PresetRow row = row_of(plugin, list.keep, e.preset.params);
        row.id = e.id;
        row.name = e.preset.name;
        row.group = e.user ? kUserPresetGroup : e.preset.group;
        row.user = e.user;
        rows.push_back(std::move(row));
    }
    gather_groups(rows);
    return rows;
}

ParamValues preset_values(const api::PluginInfo& plugin, const std::set<std::string>& keep, const ParamValues& now) {
    ParamValues out;
    for (const api::PluginParam& p : plugin.params) {
        const auto it = now.find(p.key);
        if (it != now.end() && in_presets(p, keep)) out.insert(*it);
    }
    return out;
}

const PresetRow* find_row(const std::vector<PresetRow>& rows, const std::string& id) {
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const PresetRow& r) { return r.id == id; });
    return it == rows.end() ? nullptr : &*it;
}

const PresetRow* matching_row(const std::vector<PresetRow>& rows, const ParamValues& now, const std::string& last) {
    if (const PresetRow* r = find_row(rows, last); r != nullptr && same(r->values, now)) return r;
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const PresetRow& r) { return same(r.values, now); });
    return it == rows.end() ? nullptr : &*it;
}

}  // namespace sonora::ui
