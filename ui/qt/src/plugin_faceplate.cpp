// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_faceplate.h"

#include <algorithm>

namespace sonora::ui {
namespace {

// The LV2 bundles' URI (plugins/native/format/CMakeLists.txt).
constexpr const char* kNativeUri = "urn:sonora:native:";

bool has_param(const api::PluginInfo& p, const std::string& key) {
    return std::any_of(p.params.begin(), p.params.end(), [&](const api::PluginParam& q) { return q.key == key; });
}

// Every processor ships as two bundles, stereo and mono
// (plugins/native/format/CMakeLists.txt: "<name>" and "<name>-mono", the
// second named "... (mono)"); a mono track gets the mono one, and its
// faceplate is the same. A VST3 entry's id is a class id, so there the
// vendor and the name decide.
bool is_native(const api::PluginInfo& p, const Faceplate& f) {
    const std::string uri = std::string(kNativeUri) + f.native;
    if (p.id == uri || p.id == uri + "-mono") return true;
    return p.vendor == "Sonora" && (p.name == f.name || p.name == f.name + " (mono)");
}

std::vector<Faceplate> build() {
    std::vector<Faceplate> all = {
        // The reissue of the manual's circuit, shown as AS-2R; AS-2A is the owner's circuit (ADR-0356).
        {"lume", "opto", "AS-2R", "AS-2R", {"peak_reduction", "gain", "mode"}},
        {"as2a", "as2a", "AS-2A", "AS-2A", {"gain", "peak_reduction", "mode", "meter_mode", "sc_hp"}},
        {"talon", "fet", "AS-1175", "AS-1175", {"input", "output", "attack", "release", "ratio"}},
        {"aurea", "passiveeq", "AS-PASSIVE EQ", "AS-PASSIVE EQ",
         {"lf_boost", "lf_atten", "lf_freq", "hf_boost", "hf_q", "hf_freq", "hf_atten", "hf_atten_freq"}},
        {"tape", "tape", "AS-TAPE", "AS-TAPE", {"drive", "output", "bump", "wow", "flutter", "motion", "speed", "eq", "quality"}},
        {"echo", "delay", "AS-ECHO", "AS-ECHO",
         {"sync", "time_l", "note_l", "link", "time_r", "note_r", "tempo", "feedback", "pingpong", "hpf", "lpf", "mix"}},
    };
    for (const FaceRack& r : face_racks()) {
        Faceplate f{"rack", r.native, r.name, r.product, {}, &r};
        for (const FaceControl& c : r.controls) f.required.emplace_back(c.key);
        all.push_back(std::move(f));
    }
    return all;
}

}  // namespace

const std::vector<Faceplate>& faceplates() {
    static const std::vector<Faceplate> all = build();
    return all;
}

const Faceplate* faceplate_for(const api::PluginInfo& p) {
    for (const Faceplate& f : faceplates()) {
        if (!is_native(p, f)) continue;
        const bool whole = std::all_of(f.required.begin(), f.required.end(),
                                       [&](const std::string& key) { return has_param(p, key); });
        return whole ? &f : nullptr;
    }
    return nullptr;
}

const char* face_control_letter(FaceControlKind kind) {
    switch (kind) {
        case FaceControlKind::BigKnob: return "K";
        case FaceControlKind::SmallKnob: return "k";
        case FaceControlKind::Toggle: return "T";
        case FaceControlKind::Selector: return "S";
        case FaceControlKind::Dial: return "D";
    }
    return "k";
}

}  // namespace sonora::ui
