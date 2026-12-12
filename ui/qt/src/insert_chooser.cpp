// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertController's plugin chooser (ADR-0249): what the catalog offers a
// track, grouped by kind, and why a plugin cannot go on it. Split from
// insert_controller.cpp to keep that file's size down; no state of its own.
#include <algorithm>
#include <cctype>
#include <utility>

#include "insert_controller.h"
#include "sonora/api/chain_width.h"
#include "plugin_format_choice.h"
#include "plugin_groups.h"

namespace sonora::ui {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// What the search box looks at: the name and vendor, and also the group
// heading and the declared categories, so "reverb" finds a plugin whose name
// does not say so.
bool matches(const api::PluginInfo& p, const std::string& needle) {
    if (needle.empty()) return true;
    const auto has = [&](const std::string& s) { return lower(s).find(needle) != std::string::npos; };
    if (has(p.name) || has(p.vendor) || has(group_of(p))) return true;
    return std::any_of(p.categories.begin(), p.categories.end(),
                       [&](const std::string& c) { return c != "Fx" && has(c); });
}

}  // namespace

// A plugin the chooser lists for `track`: one that fits it, or any plugin
// when the operator asked for every format (or no track is known).
bool InsertController::listed(const api::PluginInfo& p, int t, bool show_all) const {
    if (show_all) return true;
    const model::TrackEdit* tr = track(t);
    return tr != nullptr && fits_at(p, *tr);
}

bool InsertController::fits_at(const api::PluginInfo& p, const model::TrackEdit& t) const {
    if (!p.usable) return false;
    if (browse_slot_ < 0) return fits(p, t.channels);
    // The chain before the slot, the insert the slot holds left out (a
    // replace), then this plug-in: the engine's walk (api/chain_width.h).
    std::vector<const model::Insert*> before;
    for (const model::Insert& in : t.inserts)
        if (in.active && in.slot < browse_slot_) before.push_back(&in);
    std::sort(before.begin(), before.end(),
              [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
    std::vector<api::InsertShape> shapes;
    for (const model::Insert* in : before) {
        api::InsertShape s;
        for (const api::PluginInfo& c : catalog_.plugins)
            if (static_cast<int>(c.format) == static_cast<int>(in->plugin.format) && c.id == in->plugin.id)
                s = api::InsertShape{c.inputs, c.outputs, c.widen};
        shapes.push_back(s);
    }
    const api::ChainWidth w = api::chain_width(t.channels, shapes);
    const uint16_t at = w.widths.empty() ? t.channels : w.widths.back();
    return api::width_step(t.channels, at, w.widened_at >= 0, api::InsertShape{p.inputs, p.outputs, p.widen}) !=
           api::WidthStep::Refuse;
}

std::vector<std::string> InsertController::categories(int t, bool show_all) const {
    std::vector<bool> present(plugin_group_names().size(), false);
    const std::vector<bool> yields = format_twin_yields(catalog_.plugins);
    for (std::size_t i = 0; i < catalog_.plugins.size(); ++i) {
        const api::PluginInfo& p = catalog_.plugins[i];
        if (yields[i] || !listed(p, t, show_all)) continue;
        const auto& names = plugin_group_names();
        const auto at = std::find(names.begin(), names.end(), group_of(p));
        present[static_cast<std::size_t>(at - names.begin())] = true;
    }
    std::vector<std::string> out;
    for (std::size_t i = 0; i < present.size(); ++i) {
        if (present[i]) out.push_back(plugin_group_names()[i]);
    }
    return out;
}

std::vector<int> InsertController::browse(const std::string& group, const std::string& search,
                                          int t, bool show_all) const {
    const std::string needle = lower(search);
    const auto& names = plugin_group_names();
    std::vector<std::pair<std::size_t, int>> keyed;   // group rank, catalog index
    const std::vector<bool> yields = format_twin_yields(catalog_.plugins);
    for (std::size_t i = 0; i < catalog_.plugins.size(); ++i) {
        const api::PluginInfo& p = catalog_.plugins[i];
        if (yields[i] || !listed(p, t, show_all)) continue;
        const std::string g = group_of(p);
        if (!group.empty() && g != group) continue;
        if (!matches(p, needle)) continue;
        keyed.emplace_back(static_cast<std::size_t>(std::find(names.begin(), names.end(), g) -
                                                    names.begin()),
                           static_cast<int>(i));
    }
    std::sort(keyed.begin(), keyed.end(), [this](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first < b.first;
        return lower(catalog_.plugins[static_cast<std::size_t>(a.second)].name) <
               lower(catalog_.plugins[static_cast<std::size_t>(b.second)].name);
    });
    std::vector<int> out;
    for (const auto& k : keyed) out.push_back(k.second);
    return out;
}

std::vector<int> InsertController::hidden(const std::string& group, const std::string& search,
                                          int t) const {
    const std::vector<int> shown = browse(group, search, t, false);
    std::vector<int> out;
    for (const int i : browse(group, search, t, true)) {
        if (std::find(shown.begin(), shown.end(), i) == shown.end()) out.push_back(i);
    }
    return out;
}

std::string InsertController::refusal(int index, int t) const {
    if (index < 0 || index >= static_cast<int>(catalog_.plugins.size())) {
        return "no such plugin in the engine's catalog";
    }
    const api::PluginInfo& p = catalog_.plugins[static_cast<std::size_t>(index)];
    const model::TrackEdit* tr = track(t);
    if (tr == nullptr) return "there is no track " + std::to_string(t + 1);
    if (fits_at(p, *tr)) return {};
    if (!p.usable) return p.name + " cannot be used: " + p.refusal;
    return p.name + " is " + channels_word(p.inputs) +
           (p.outputs != p.inputs ? " in, " + channels_word(p.outputs) + " out" : "") + "; " +
           tr->name + " is " + channels_word(tr->channels);
}

}  // namespace sonora::ui
