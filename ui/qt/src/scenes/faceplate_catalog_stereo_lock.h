// SPDX-License-Identifier: GPL-3.0-or-later
//
// The catalog entry of AS Stereo Lock as its processor will describe it (plan
// as-stereo-lock section 5: ranges, defaults and tapers; the parameter ids are
// stereo_lock_layout.h's assumption), with the 24 meters of its telemetry slot
// in the order stereo_lock_layout.h assumes. A fixture: the editor's tests and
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
    }
    api::PluginInfo info = entry("stereo_lock", "AS Stereo Lock", std::move(params), false);
    // Only the band readings: the telemetry slot is the 24 floats (stereo_lock_layout.h, kStereoLockFirstSlot).
    info.meters.clear();
    const uint32_t first = 0;
    static const char* const kWhat[kStereoLockFloatsPerBand] = {"balance_in", "balance_out", "corr_in", "corr_out"};
    static std::string ids[kStereoLockBands * kStereoLockFloatsPerBand];
    for (int b = 0; b < kStereoLockBands; ++b)
        for (int w = 0; w < kStereoLockFloatsPerBand; ++w) {
            std::string& id = ids[stereo_lock_slot(b, w)];
            id = "b" + std::to_string(b) + "_" + kWhat[w];
            const bool corr = w >= 2;
            info.meters.push_back(meter(id.c_str(), id.c_str(), api::PluginMeterKind::Other, corr ? -1.0f : -6.0f, corr ? 1.0f : 6.0f));
        }
    for (uint32_t i = first; i < info.meters.size(); ++i) info.meters[i].slot = i;
    return info;
}

}  // namespace sonora::ui::facecat
