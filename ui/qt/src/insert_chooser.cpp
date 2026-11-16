// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertController's plugin chooser: what the catalog offers a track, and
// why a plugin cannot go on it. Split from insert_controller.cpp to keep
// that file's size down; no state of its own.
#include "insert_controller.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace sonora::ui {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string channels_text(uint32_t n) {
    return n == 1 ? "mono" : n == 2 ? "stereo" : std::to_string(n) + "-channel";
}

}  // namespace

// --- the chooser ---

std::vector<std::string> InsertController::categories() const {
    std::set<std::string> all;
    for (const api::PluginInfo& p : catalog_.plugins) {
        for (const std::string& c : p.categories) {
            if (!c.empty() && c != "Fx") all.insert(c);
        }
    }
    return {all.begin(), all.end()};
}

std::vector<int> InsertController::browse(const std::string& category,
                                          const std::string& search) const {
    const std::string needle = lower(search);
    std::vector<int> out;
    for (std::size_t i = 0; i < catalog_.plugins.size(); ++i) {
        const api::PluginInfo& p = catalog_.plugins[i];
        if (!category.empty() &&
            std::find(p.categories.begin(), p.categories.end(), category) == p.categories.end()) {
            continue;
        }
        if (!needle.empty() && lower(p.name).find(needle) == std::string::npos &&
            lower(p.vendor).find(needle) == std::string::npos) {
            continue;
        }
        out.push_back(static_cast<int>(i));
    }
    std::sort(out.begin(), out.end(), [this](int a, int b) {
        return lower(catalog_.plugins[static_cast<std::size_t>(a)].name) <
               lower(catalog_.plugins[static_cast<std::size_t>(b)].name);
    });
    return out;
}

std::string InsertController::refusal(int index, int t) const {
    if (index < 0 || index >= static_cast<int>(catalog_.plugins.size())) {
        return "no such plugin in the engine's catalog";
    }
    const api::PluginInfo& p = catalog_.plugins[static_cast<std::size_t>(index)];
    if (!p.usable) return p.name + " cannot be used: " + p.refusal;
    const TrackEdit* tr = track(t);
    if (tr == nullptr) return "there is no track " + std::to_string(t + 1);
    if (p.inputs != tr->channels || p.outputs != tr->channels) {
        return p.name + " is " + channels_text(p.inputs) +
               (p.outputs != p.inputs ? " in, " + channels_text(p.outputs) + " out" : "") +
               "; " + tr->name + " is " + channels_text(tr->channels);
    }
    return {};
}

}  // namespace sonora::ui
