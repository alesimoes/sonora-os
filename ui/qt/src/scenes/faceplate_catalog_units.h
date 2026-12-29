// SPDX-License-Identifier: GPL-3.0-or-later
//
// The racks' processors with their real ranges, units, defaults and labels
// (plugins/native/<unit>/src), for the scenes and the control test: the
// placeholder entry of rack_entry (0 to 1) would show values no unit has.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "faceplate_catalog.h"

namespace sonora::ui::facecat {

inline api::PluginParam real(const char* key, const char* name, float lo, float hi, float def, const char* unit) {
    return knob(key, name, lo, hi, def, unit, "");
}
inline api::PluginParam real_log(const char* key, const char* name, float lo, float hi, float def, const char* unit) {
    api::PluginParam p = real(key, name, lo, hi, def, unit);
    p.flags |= api::kParamLogarithmic;
    return p;
}
inline api::PluginParam real_choice(const char* key, const char* name, std::vector<std::string> labels, float def = 0) {
    api::PluginParam p = choice(key, name, std::move(labels), "");
    p.default_value = def;
    return p;
}

// Meters in the processor's own order, each in its slot.
inline api::PluginInfo real_unit(const char* native, const char* name, std::vector<api::PluginParam> params,
                                 std::vector<api::PluginMeterInfo> meters) {
    api::PluginInfo info = entry(native, name, std::move(params), false);
    info.meters = std::move(meters);
    for (uint32_t i = 0; i < info.meters.size(); ++i) info.meters[i].slot = i;
    return info;
}
inline std::vector<api::PluginMeterInfo> levels(std::vector<api::PluginMeterInfo> more = {}) {
    std::vector<api::PluginMeterInfo> m = {meter("in", "Input", api::PluginMeterKind::InputLevel, -60.0f, 0.0f),
                                           meter("out", "Output", api::PluginMeterKind::OutputLevel, -60.0f, 0.0f)};
    m.insert(m.end(), more.begin(), more.end());
    return m;
}
inline std::vector<api::PluginMeterInfo> dynamics_levels() {
    std::vector<api::PluginMeterInfo> m = levels();
    m.insert(m.begin(), meter("gr", "Gain reduction", api::PluginMeterKind::GainReduction, 0.0f, 24.0f));
    return m;
}
inline api::PluginMeterInfo other(const char* id, const char* name, float lo, float hi) {
    return meter(id, name, api::PluginMeterKind::Other, lo, hi);
}

inline api::PluginInfo punch() {
    return real_unit("punch", "AS Punch",
        {real("input", "Input", -12, 36, 0, "dB"), real_log("attack", "Attack", 0.05f, 50, 10, "ms"),
         real_log("release", "Release", 50, 3500, 200, "ms"),
         real_choice("ratio", "Ratio", {"1:1", "2:1", "3:1", "4:1", "6:1", "10:1 opto", "20:1", "limit", "all buttons"}, 3),
         real("output", "Output", -24, 24, 0, "dB"), real_choice("distortion", "Distortion", {"clean", "even", "odd"}),
         toggle("sc_hpf", "Detector high-pass 100 Hz", 0, ""), toggle("link", "Stereo link", 1, ""),
         real("mix", "Mix", 0, 100, 100, "%"), toggle("external_sc", "External key", 0, ""),
         real_choice("quality", "Quality", {"eco (no latency)", "standard (4x)", "high (8x)"})},
        dynamics_levels());
}

inline api::PluginInfo exciter() {
    return real_unit("exciter", "AS Exciter",
        {real_log("high_tune", "High tune", 600, 5000, 2500, "Hz"), real("high_drive", "High drive", 0, 100, 40, "%"),
         real("high_mix", "High mix", 0, 100, 25, "%"), real_log("low_tune", "Low tune", 50, 200, 90, "Hz"),
         real("low_drive", "Low drive", 0, 100, 40, "%"), real("low_mix", "Low mix", 0, 100, 0, "%"),
         real("output", "Output", -12, 12, 0, "dB"), real_choice("listen", "Listen", {"off", "added"}),
         real_choice("quality", "Quality", {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"}, 3)},
        levels({other("added", "Added", -60, 0)}));
}

inline api::PluginInfo vocal_rider() {
    return real_unit("vocal_rider", "AS Vocal Rider",
        {real("target", "Target", -36, -6, -18, "dB"), real("range_min", "Range down", -12, 0, -6, "dB"),
         real("range_max", "Range up", 0, 12, 6, "dB"), real_choice("attack", "Attack", {"slow", "fast"}),
         real("idle_level", "Idle level", -70, -20, -45, "dB"), real("output", "Output", -12, 12, 0, "dB")},
        levels({other("ride", "Fader", -12, 12), other("level", "Voice level", -60, 0), other("active", "Riding", 0, 1)}));
}

inline api::PluginInfo spring() {
    return real_unit("spring", "AS Spring",
        {real_choice("tank", "Tank", {"studio", "amp"}), real_log("decay", "Decay", 1, 4.5f, 2.2f, "s"),
         real("predelay", "Pre-delay", 0, 200, 0, "ms"), real_log("low_cut", "Low cut", 20, 1000, 120, "Hz"),
         real("bass", "Bass", -12, 12, 0, "dB"), real("treble", "Treble", -12, 12, 0, "dB"),
         real("width", "Width", 0, 100, 100, "%"), real("mix", "Mix", 0, 100, 25, "%"),
         toggle("limiter", "Limiter", 1, "")},
        dynamics_levels());
}

inline api::PluginInfo filter() {
    return real_unit("filter", "AS Filter",
        {real_log("cutoff", "Cutoff", 50, 12800, 1000, "Hz"), real("resonance", "Resonance", 0, 100, 20, "%"),
         real_choice("poles", "Poles", {"2", "4"}, 1),
         real("env_amount", "Envelope amount (octaves)", -5, 5, 0, "oct"),
         real("env_sens", "Envelope sensitivity", 0, 36, 12, "dB"),
         real_choice("response", "Envelope response", {"smooth", "fast"}), real("drive", "Drive", 0, 24, 0, "dB"),
         real("mix", "Mix", 0, 100, 100, "%"), real("output", "Output", -24, 12, 0, "dB"),
         real_choice("quality", "Quality", {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"}, 3)},
        levels());
}

inline api::PluginInfo rotary() {
    return real_unit("rotary", "AS Rotary",
        {real_choice("speed", "Speed", {"slow", "fast", "brake"}), real_log("ramp", "Ramp time", 25, 400, 100, "%"),
         real("balance", "Horn / drum", -12, 12, 0, "dB"), real("distance", "Mic distance", 0, 100, 30, "%"),
         real("width", "Mic width", 0, 100, 80, "%"), real("mix", "Mix", 0, 100, 100, "%"),
         real("output", "Output", -24, 12, 0, "dB")},
        {other("horn_rpm", "Horn speed", 0, 420), other("drum_rpm", "Drum speed", 0, 420)});
}

inline api::PluginInfo micro_pitch() {
    return real_unit("micro_pitch", "AS Micro Pitch",
        {real_choice("mode", "Mode", {"detune", "doubler"}), real("detune_a", "Detune up", 0, 50, 9, "ct"),
         real("detune_b", "Detune down", 0, 50, 9, "ct"), real("delay_a", "Delay up", 10, 60, 15, "ms"),
         real("delay_b", "Delay down", 10, 60, 22, "ms"), real("width", "Width", 0, 100, 100, "%"),
         real("mono_safety", "Mono safety", 0, 100, 100, "%"), toggle("low_cut_on", "Voice low cut in", 1, ""),
         real_log("low_cut", "Voice low cut", 40, 1000, 300, "Hz"), real("mix", "Mix", 0, 100, 35, "%")},
        levels());
}

inline api::PluginInfo root() {
    return real_unit("root", "AS Root",
        {real("note", "Note", 0, 500, 0, "Hz"), real_choice("mode", "Mode", {"Enhance", "Generate"}),
         real("boost", "Boost", 0, 12, 6, "dB"), real_log("focus", "Focus", 1, 8, 4, ""),
         real("level", "Tone level", -36, 0, -14, "dB"), real_log("glide", "Glide", 5, 100, 25, "ms"),
         real_choice("tail_mode", "Boost mode", {"No tail", "Tail"}),
         real("tail", "Tail", 50, 800, 250, "ms"), real("tail_amount", "Tail amount", -30, 0, -14, "dB"),
         real("limit", "Limit", -36, 0, -3, "dB"), real("duck", "Duck", 0, 24, 0, "dB"),
         real("duck_threshold", "Duck threshold", -60, 0, -30, "dB"),
         real_choice("listen", "Listen", {"Off", "Added"})},
        levels({other("note_hz", "Note", 0, 500), other("added", "Added", -60, 0)}));
}

inline api::PluginInfo stepped_eq() {
    const std::vector<std::string> qs = {"auto", "0.5", "1", "2", "3"}, shapes = {"shelf", "peak"};
    return real_unit("stepped_eq", "AS Stepped EQ",
        {real_choice("low_freq", "Low frequency", {"30 Hz", "40 Hz", "60 Hz", "100 Hz", "200 Hz", "300 Hz", "400 Hz"}, 3),
         real("low_gain", "Low gain", -12, 12, 0, "dB"), real_choice("low_shape", "Low shape", shapes),
         real_choice("low_q", "Low Q", qs),
         real_choice("lowmid_freq", "Low mid frequency",
                     {"80 Hz", "150 Hz", "200 Hz", "300 Hz", "500 Hz", "700 Hz", "1 kHz"}, 3),
         real("lowmid_gain", "Low mid gain", -12, 12, 0, "dB"),
         real_choice("highmid_freq", "High mid frequency",
                     {"800 Hz", "1.5 kHz", "2.5 kHz", "3.5 kHz", "5 kHz", "8 kHz", "10 kHz"}, 3),
         real("highmid_gain", "High mid gain", -12, 12, 0, "dB"),
         real_choice("high_freq", "High frequency",
                     {"2.5 kHz", "5 kHz", "7 kHz", "10 kHz", "12 kHz", "15 kHz", "20 kHz"}, 3),
         real("high_gain", "High gain", -12, 12, 0, "dB"), real_choice("high_shape", "High shape", shapes),
         real_choice("high_q", "High Q", qs), real("output", "Output", -12, 12, 0, "dB")},
        levels());
}

inline api::PluginInfo air() {
    const auto band = [](const char* key, const char* name, float lo, float hi) {
        return real(key, name, lo, hi, 0, "dB");
    };
    return real_unit("air", "AS Air",
        {band("g10", "10 Hz", -4.5f, 15), band("g40", "40 Hz", -4.5f, 15), band("g160", "160 Hz", -4.5f, 15),
         band("g650", "650 Hz", -4.5f, 15), band("g2k5", "2.5 kHz shelf", -4.5f, 15), band("g_air", "Air", 0, 15),
         real_choice("air_freq", "Air frequency", {"2.5 kHz", "5 kHz", "10 kHz", "15 kHz", "20 kHz", "40 kHz"}, 2),
         real_choice("low_q_law", "Low Q law", {"Classic", "Manual"}), real_log("low_q", "Low Q", 0.3f, 3, 0.6f, ""),
         real_choice("high_q_law", "High Q law", {"Classic", "Manual"}),
         real_log("high_q", "High Q", 0.3f, 1.4f, 0.6f, ""), real("output", "Output", -12, 12, 0, "dB")},
        levels());
}

// As plugins/native/tonaltrim/src/processor.cpp declares it, sections and all;
// without match_level, which is state and not a control.
inline api::PluginInfo tonaltrim() {
    api::PluginInfo info = real_unit("tonaltrim", "AS Tonal Trim",
        {real("depth", "Depth", 0, 100, 50, "%"), real("range", "Range", 0.5f, 3, 3, "dB"),
         real_log("speed", "Speed", 0.5f, 4, 1, "x"), real("tonal", "Tonal / Peaks", 0, 100, 50, "%"),
         real_log("low", "Low limit", 30, 16000, 30, "Hz"), real_log("high", "High limit", 30, 16000, 16000, "Hz"),
         real_choice("stereo", "Stereo", {"Linked", "Mid/Side"}), toggle("match", "Level match", 1, ""),
         real_choice("target", "Target", {"Neutral", "Warm", "Open", "File"}),
         real_choice("mode", "Mode", {"Adaptive", "Match"}), real("match_range", "Match range", 0.5f, 18, 12, "dB"),
         real_log("match_average", "Match average", 1, 600, 30, "s"), real("match_depth", "Match depth", 0, 100, 100, "%"),
         real_choice("role", "Role",
                     {"None", "Guitar", "Bass", "Kick", "Snare", "Toms", "Overheads", "Vocal", "Keys", "Mix"}),
         real_choice("match_band", "Match band", {"Guitar", "Mix"}), toggle("match_lock", "Match lock", 0, ""),
         real("match_take", "Learn", 0, 9999, 0, ""), real_log("match_low", "Low cut", 20, 20000, 20, "Hz"),
         real_log("match_high", "High cut", 20, 20000, 20000, "Hz")},
        levels());
    for (api::PluginParam& p : info.params) {
        const bool limits = p.key == "low" || p.key == "high" || p.key == "stereo" || p.key == "match_low" ||
                            p.key == "match_high";
        const bool trim = p.key == "depth" || p.key == "range" || p.key == "speed" || p.key == "tonal";
        p.section = p.key == "lv2_enabled" ? "" : p.key == "match" ? "ab" : limits ? "limits" : trim ? "trim" : "target";
    }
    return info;
}

// The real entry of a rack or console unit, or nothing for one not listed.
inline std::optional<api::PluginInfo> real_entry(const std::string& native) {
    static const std::pair<const char*, api::PluginInfo (*)()> units[] = {
        {"punch", punch},         {"exciter", exciter},       {"vocal_rider", vocal_rider},
        {"spring", spring},       {"filter", filter},         {"rotary", rotary},
        {"micro_pitch", micro_pitch}, {"root", root},         {"stepped_eq", stepped_eq},
        {"air", air},             {"console_eq", console_eq}, {"channel", channel},
        {"drumtrigger", drumtrigger},   {"tonaltrim", tonaltrim}};
    for (const auto& [name, make] : units)
        if (native == name) return make();
    return std::nullopt;
}

}  // namespace sonora::ui::facecat
