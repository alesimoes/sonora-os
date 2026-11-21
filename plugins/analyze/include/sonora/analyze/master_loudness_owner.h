// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness ownership rule (ADR-0318 §4, plan §1 "Loudness ownership"):
// one stage owns loudness, never two normalisations in cascade. When the
// Master's last active insert is the mastering console a Master Assistant
// plan placed (it carries the assistant's tag, a ceiling, and auto-level off),
// the Bounce window opens with Normalise off and disabled and the line
// "Loudness set by the master chain (target -12 LUFS, -2 dBTP)"; the owner
// may Override, and a positive override gain warns that peaks will pass the
// chain's ceiling (the bounce stage caps only at -1 dBFS sample peak).
// Without an assistant chain the bounce behaves as it does today.
//
// The rule and its strings live here, pure and testable; the Bounce window
// (PR-C) only reads them. Offline / control thread; allocates.
#pragma once

#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/model/model.h"

namespace sonora::analyze {

// Appended to the plugin name of every insert a Master Assistant plan adds;
// how a later plan finds and replaces its own chain.
constexpr const char* kMasterAssistantTag = " (Master Assistant)";

inline bool has_master_assistant_tag(const std::string& name) {
    const std::string tag = kMasterAssistantTag;
    return name.size() >= tag.size() && name.compare(name.size() - tag.size(), tag.size(), tag) == 0;
}

struct LoudnessOwner {
    bool owned = false;
    double target_lufs = 0.0;
    double ceiling_dbtp = 0.0;
};

inline const model::ParamValue* master_param(const model::InsertMix& m, const char* key) {
    for (const auto& p : m.params)
        if (p.key == key) return &p;
    return nullptr;
}

// `master` is EditState::master_inserts, `mix` the snapshot's MixState (the
// console's values live there).
inline LoudnessOwner master_loudness_owner(const std::vector<model::Insert>& master, const model::MixState& mix) {
    const model::Insert* last = nullptr;
    for (const auto& ins : master)
        if (ins.active && (!last || ins.slot > last->slot)) last = &ins;
    LoudnessOwner o;
    if (!last || last->plugin.id != "urn:sonora:native:mastering" || !has_master_assistant_tag(last->plugin.name))
        return o;
    const model::InsertMix* values = mix.find_insert(last->id);
    if (!values || values->bypass) return o;
    const model::ParamValue* ceiling = master_param(*values, "ceiling");
    const model::ParamValue* auto_level = master_param(*values, "auto_level");
    const model::ParamValue* target = master_param(*values, "target_lufs");
    // Auto-level on would be a second, time-varying normaliser: not ours.
    if (!ceiling || !target || (auto_level && auto_level->value > 0.5f)) return o;
    o.owned = true;
    o.target_lufs = target->value;
    o.ceiling_dbtp = ceiling->value;
    return o;
}

inline std::string loudness_owned_line(const LoudnessOwner& o) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "Loudness set by the master chain (target %.0f LUFS, %.0f dBTP)", o.target_lufs,
                  o.ceiling_dbtp);
    return buf;
}

// Normalise opens off and disabled when owned; the operator may still turn it
// on ("Override"). Without an assistant chain it is today's default (on).
inline bool bounce_normalise_default(const LoudnessOwner& o, bool today_default) {
    return o.owned ? false : today_default;
}

// An override that would add gain on top of a limited master: peaks pass the
// chain's ceiling. The bounce stage's own cap is -1 dBFS sample peak only.
inline bool override_warns(const LoudnessOwner& o, double override_gain_db) {
    return o.owned && override_gain_db > 0.0;
}

}  // namespace sonora::analyze
