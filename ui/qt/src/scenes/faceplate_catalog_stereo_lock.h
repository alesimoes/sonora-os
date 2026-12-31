// SPDX-License-Identifier: GPL-3.0-or-later
//
// The catalog entry of AS Stereo Lock as its processor will describe it (plugins/native/stereo_lock/src/descriptor_params.cpp:
// ranges, defaults, tapers and ids), with its four band-reading curves. A fixture: the editor's tests and
// a picture of the panel share it; it makes no sound.
#pragma once

#include "faceplate_catalog.h"
#include "stereo_lock_layout.h"

namespace sonora::ui::facecat {

inline api::PluginParam log_knob(const char* key, const char* name, float lo, float hi, float def, const char* unit) {
    api::PluginParam p = knob(key, name, lo, hi, def, unit, "");
    p.flags |= api::kParamLogarithmic;
    return p;
}

inline api::PluginInfo stereo_lock() {
    std::vector<api::PluginParam> params = {
        knob("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", ""),
        knob("output", "Output", -12.0f, 12.0f, 0.0f, "dB", ""),
        knob("threshold", "Threshold", 0.0f, 3.0f, 0.5f, "dB", ""),
        log_knob("window", "Window", 50.0f, 500.0f, 200.0f, "ms"),
        log_knob("attack", "Attack", 5.0f, 500.0f, 80.0f, "ms"),
        log_knob("release", "Release", 50.0f, 5000.0f, 800.0f, "ms"),
    };
    const float xover[5] = {150.0f, 400.0f, 2000.0f, 8000.0f, 12000.0f};
    for (int m = 0; m < 5; ++m) {
        static std::string names[5];
        names[m] = "Crossover " + std::to_string(m + 1);
        static std::string keys[5];
        keys[m] = stereo_lock_xover_key(m);
        params.push_back(log_knob(keys[m].c_str(), names[m].c_str(), 40.0f, 18000.0f, xover[m], "Hz"));
    }
    // Balance on/off, Max, Target, Amount by band (plan section 5).
    const bool bal[6] = {false, true, true, true, true, true};
    const float max[6] = {3, 3, 3, 3, 4, 6};
    const float target[6] = {0.80f, 0.65f, 0.50f, 0.50f, 0.50f, 0.50f};
    const float amount[6] = {0, 60, 0, 30, 60, 60};
    static std::string keep[6][4];
    for (int b = 0; b < 6; ++b) {
        const char* what[4] = {"balance", "max", "target", "amount"};
        for (int i = 0; i < 4; ++i) keep[b][i] = stereo_lock_band_key(b, what[i]);
        params.push_back(toggle(keep[b][0].c_str(), "Balance", bal[b] ? 1.0f : 0.0f, ""));
        params.push_back(knob(keep[b][1].c_str(), "Max", 0.0f, 6.0f, max[b], "dB", ""));
        params.push_back(knob(keep[b][2].c_str(), "Target", 0.0f, 0.95f, target[b], "", ""));
        params.push_back(knob(keep[b][3].c_str(), "Amount", 0.0f, 100.0f, amount[b], "%", ""));
        const auto key = [b](const char* w) { return stereo_lock_band_key(b, w); };
        params.push_back(knob(key("bal_depth").c_str(), "Centre depth", 0.0f, 100.0f, 50.0f, "%", ""));
        params.push_back(knob(key("depth").c_str(), "Narrow depth", 0.0f, 100.0f, b == 0 ? 0.0f : 50.0f, "%", ""));
        params.push_back(knob(key("range").c_str(), "Max narrow", 0.0f, 18.0f, 6.0f, "dB", ""));
        params.push_back(log_knob(key("attack").c_str(), "Attack", 10.0f, 5000.0f, 300.0f, "ms"));
        params.push_back(log_knob(key("release").c_str(), "Release", 50.0f, 10000.0f, 2000.0f, "ms"));
        params.push_back(toggle(key("solo").c_str(), "Solo", 0.0f, ""));
        params.push_back(choice(key("comp").c_str(), "Compress", {"Off", "Mid", "Side", "Both"}, ""));
        params.push_back(knob(key("comp_thr").c_str(), "Comp threshold", -60.0f, 0.0f, -24.0f, "dB", ""));
        params.push_back(log_knob(key("comp_ratio").c_str(), "Comp ratio", 1.0f, 10.0f, 2.0f, ""));
        params.push_back(log_knob(key("comp_att").c_str(), "Comp attack", 0.5f, 200.0f, 20.0f, "ms"));
        params.push_back(log_knob(key("comp_rel").c_str(), "Comp release", 20.0f, 2000.0f, 200.0f, "ms"));
        params.push_back(knob(key("comp_gain").c_str(), "Comp make-up", 0.0f, 12.0f, 0.0f, "dB", ""));
    }
    params.push_back(knob("strength", "Strength", 0.0f, 100.0f, 100.0f, "%", ""));
    params.push_back(choice("monitor", "Monitor", {"Stereo", "Mid", "Side", "Removed"}, ""));
    params.push_back(choice("law", "Law", {"Old", "Proportional"}, ""));
    params.insert(params.begin(), toggle("bypass", "Bypass", 0.0f, ""));
    api::PluginInfo info = entry("stereo_lock", "AS Stereo Lock", std::move(params), false);
    // Four curves, six points a series (stereo_lock_layout.h); the region holds 16 meters at most.
    info.meters.clear();
    for (int w = 0; w < kStereoLockCurves; ++w) {
        api::PluginCurveInfo c;
        c.slot = static_cast<uint32_t>(w);
        c.id = stereo_lock_curve_id(w);
        c.name = c.id;
        c.points = static_cast<uint32_t>(stereo_lock_series(w) * kStereoLockBands);
        c.x_log = false;
        c.x_min = 0.0f;
        c.x_max = static_cast<float>(c.points - 1);
        const float span[kStereoLockCurves][2] = {{-6.0f, 6.0f}, {-1.0f, 1.0f}, {-60.0f, 60.0f}, {0.0f, 24.0f}};
        c.y_min = span[w][0];
        c.y_max = span[w][1];
        info.curves.push_back(c);
    }
    return info;
}

}  // namespace sonora::ui::facecat
