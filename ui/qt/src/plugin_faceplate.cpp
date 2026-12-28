// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_faceplate.h"

#include <algorithm>

#include "mastering2_layout.h"
#include "stereo_lock_layout.h"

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

// Everything AS Channel's panel carries: all of the strip but its bypass,
// which is the panel's IN.
std::vector<std::string> channel_keys() {
    return {"input", "phase", "hpf_freq", "hpf_q", "lpf_freq", "lpf_q", "filter_pos", "order", "eq_type", "eq_in",
            "hf_gain", "hf_freq", "hf_q", "hf_bell", "hmf_gain", "hmf_freq", "hmf_q", "lmf_gain", "lmf_freq",
            "lmf_q", "lf_gain", "lf_freq", "lf_q", "lf_bell", "comp_in", "comp_ratio", "comp_threshold",
            "comp_release", "comp_fast", "comp_soft", "comp_lin_release", "comp_makeup", "comp_mix", "link",
            "gate_in", "gate_threshold", "gate_range", "gate_release", "gate_mode", "gate_fast", "gate_hold",
            "gate_hysteresis", "external_sc", "listen", "output"};
}

std::vector<Faceplate> build() {
    std::vector<Faceplate> all = {
        {"lume", "opto", "AS-2A", "AS-2A", {"peak_reduction", "gain", "mode"}},
        {"talon", "fet", "AS-1176", "AS-1176", {"input", "output", "attack", "release", "ratio"}},
        {"aurea", "passiveeq", "AS Tube EQ", "AS Tube EQ",
         {"lf_boost", "lf_atten", "lf_freq", "hf_boost", "hf_q", "hf_freq", "hf_atten", "hf_atten_freq",
          "mid_in", "mid_lo_boost", "mid_lo_freq", "mid_dip", "mid_dip_freq", "mid_hi_boost", "mid_hi_freq"}},
        {"consoleeq", "console_eq", "AS Console EQ", "AS Console EQ",
         {"drive", "high_freq", "high_q", "high_bell", "high_gain", "mid_freq", "mid_gain", "mid_q", "low_q",
          "low_bell", "low_freq", "low_gain", "hpf_freq", "hpf_q", "eq_in", "phase", "output"}},
        {"tape", "tape", "AS Tape", "AS Tape", {"drive", "output", "bump", "wow", "flutter", "motion", "speed", "eq", "quality", "voicing"}},
        {"echo", "delay", "AS Echo", "AS Echo",
         {"sync", "time_l", "note_l", "link", "time_r", "note_r", "tempo", "feedback", "pingpong", "hpf", "lpf", "mix",
          "character", "wear"}},
        {"dehum", "dehum", "AS De-Hum", "AS De-Hum",
         {"mains", "top", "depth", "width", "adapt", "taper", "mode", "hold", "learn", "listen"}},
        // The bypass is the panel's own switch; the other 35 parameters are all on it.
        {"stereolock", "stereo_lock", "AS Stereo Lock", "AS Stereo Lock", stereo_lock_keys()},
        {"mastering2", "mastering2", "AS Mastering", "AS Mastering", mastering2_keys()},
        {"channel", "channel", "AS Channel", "AS Channel", channel_keys()},
        {"drumtrigger", "drumtrigger", "AS Drum Trigger", "AS Drum Trigger",
         {"drum", "threshold", "reject", "retrigger", "key_mode", "dynamics", "ref_level", "mix", "offset", "polarity",
          "tune", "length", "level", "timing", "listen"}},
    };
    for (const FaceRack& r : face_racks()) {
        Faceplate f{"rack", r.native, r.name, r.product, {}, &r};
        for (const FaceControl& c : r.controls) f.required.emplace_back(c.key);
        for (const FaceControl& c : r.detail) f.required.emplace_back(c.key);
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
