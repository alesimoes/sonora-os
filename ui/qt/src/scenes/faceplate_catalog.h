// SPDX-License-Identifier: GPL-3.0-or-later
//
// The catalog entries of the three native processors that have a faceplate,
// as the plugin host describes them: the parameter keys, ranges, steps and
// labels of plugins/native/{opto,fet,passiveeq}/src (their kParams tables).
// The faceplate scenes and the faceplate tests share them, so a picture and
// a test are of the same panel. Not the processors themselves: nothing here
// makes sound.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "plugin_faceplate.h"
#include "sonora/api/messages.h"

namespace sonora::ui::facecat {

inline api::PluginParam knob(const char* key, const char* name, float lo, float hi, float def, const char* unit,
                             const char* section) {
    api::PluginParam p;
    p.key = key;
    p.name = name;
    p.min = lo;
    p.max = hi;
    p.default_value = def;
    p.flags = api::kParamAutomatable;
    p.unit = unit;
    p.section = section;
    p.widget = static_cast<uint32_t>(api::PluginWidget::Knob);
    return p;
}

inline api::PluginParam toggle(const char* key, const char* name, float def, const char* section) {
    api::PluginParam p = knob(key, name, 0.0f, 1.0f, def, "", section);
    p.flags |= api::kParamToggle;
    p.steps = 2;
    p.labels = {"off", "on"};
    p.widget = static_cast<uint32_t>(api::PluginWidget::Switch);
    return p;
}

inline api::PluginParam choice(const char* key, const char* name, std::vector<std::string> labels,
                               const char* section) {
    api::PluginParam p = knob(key, name, 0.0f, static_cast<float>(labels.size() - 1), 0.0f, "", section);
    p.flags |= api::kParamEnum;
    p.steps = static_cast<uint32_t>(labels.size());
    p.labels = std::move(labels);
    p.widget = static_cast<uint32_t>(api::PluginWidget::Choice);
    return p;
}

inline api::PluginMeterInfo meter(const char* id, const char* name, api::PluginMeterKind kind, float lo, float hi) {
    api::PluginMeterInfo m;
    m.id = id;
    m.name = name;
    m.kind = static_cast<uint32_t>(kind);
    m.unit = "dB";
    m.min = lo;
    m.max = hi;
    return m;
}

inline api::PluginInfo entry(const char* native, const char* name, std::vector<api::PluginParam> params,
                             bool dynamics) {
    api::PluginInfo info;
    info.format = api::PluginFormat::Lv2;
    info.id = std::string("urn:sonora:native:") + native;
    info.name = name;
    info.vendor = "Sonora";
    info.version = "1.0.0";
    info.inputs = info.outputs = 2;
    // The bundle's own enable switch, first, as the plug-in host lists it for an LV2 bundle.
    params.insert(params.begin(), toggle("lv2_enabled", "Enabled", 1.0f, ""));
    for (uint32_t i = 0; i < params.size(); ++i) params[i].index = i;
    info.params = std::move(params);
    if (dynamics)
        info.meters.push_back(meter("gr", "Gain reduction", api::PluginMeterKind::GainReduction, 0.0f, 24.0f));
    info.meters.push_back(meter("in", "Input", api::PluginMeterKind::InputLevel, -60.0f, 0.0f));
    info.meters.push_back(meter("out", "Output", api::PluginMeterKind::OutputLevel, -60.0f, 0.0f));
    for (uint32_t i = 0; i < info.meters.size(); ++i) info.meters[i].slot = i;
    return info;
}

const std::vector<std::string> kQualities = {"eco (no latency)", "standard (4x)", "high (8x)"};

inline api::PluginInfo opto() {
    return entry("opto", "AS-2A",
                 {knob("peak_reduction", "Peak reduction", 0.0f, 100.0f, 70.0f, "%", "Compression"),
                  knob("gain", "Gain", -12.0f, 40.0f, 0.0f, "dB", "Compression"),
                  choice("mode", "Mode", {"compress", "limit"}, "Mode"),
                  knob("emphasis", "Side-chain emphasis", 0.0f, 100.0f, 0.0f, "%", "Side-chain"),
                  toggle("link", "Stereo link", 1.0f, "Stereo"), knob("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", "Stereo"),
                  toggle("external_sc", "External key", 0.0f, "Side-chain"),
                  choice("quality", "Quality", kQualities, "Quality")},
                 true);
}

inline api::PluginInfo fet() {
    return entry("fet", "AS-1176",
                 {knob("input", "Input", -24.0f, 24.0f, 0.0f, "dB", "Level"),
                  knob("output", "Output", -24.0f, 24.0f, 0.0f, "dB", "Level"),
                  knob("attack", "Attack", 0.1034f, 5.6034f, 0.5f, "ms", "Timing"),
                  knob("release", "Release", 59.4f, 1159.4f, 250.0f, "ms", "Timing"),
                  choice("ratio", "Ratio", {"4:1", "8:1", "12:1", "20:1", "all buttons"}, "Ratio"),
                  toggle("link", "Stereo link", 1.0f, "Stereo"), knob("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", "Stereo"),
                  toggle("external_sc", "External key", 0.0f, "Side-chain"),
                  choice("quality", "Quality", kQualities, "Quality")},
                 true);
}

inline api::PluginInfo console_eq() {
    api::PluginInfo info = entry("console_eq", "AS Console EQ",
                 {knob("drive", "Drive", -20.0f, 10.0f, 0.0f, "dB", "Input"),
                  choice("high_freq", "High frequency", {"8 kHz", "10 kHz", "12 kHz", "16 kHz"}, "High"),
                  knob("high_q", "High Q", 0.5f, 2.5f, 0.71f, "", "High"),
                  choice("high_bell", "High shape", {"shelf", "bell"}, "High"),
                  knob("high_gain", "High gain", -16.0f, 16.0f, 0.0f, "dB", "High"),
                  choice("mid_freq", "Mid frequency",
                         {"off", "360 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz", "7.2 kHz"}, "Mid"),
                  knob("mid_gain", "Mid gain", -18.0f, 18.0f, 0.0f, "dB", "Mid"),
                  knob("mid_q", "Mid Q", 0.5f, 2.5f, 0.9f, "", "Mid"),
                  knob("low_q", "Low Q", 0.5f, 2.5f, 0.71f, "", "Low"),
                  choice("low_bell", "Low shape", {"shelf", "bell"}, "Low"),
                  choice("low_freq", "Low frequency", {"off", "35 Hz", "60 Hz", "110 Hz", "220 Hz"}, "Low"),
                  knob("low_gain", "Low gain", -16.0f, 16.0f, 0.0f, "dB", "Low"),
                  choice("hpf_freq", "High pass", {"off", "50 Hz", "80 Hz", "160 Hz", "300 Hz"}, "High pass"),
                  knob("hpf_q", "High pass Q", 0.5f, 2.5f, 1.0f, "", "High pass"),
                  toggle("eq_in", "EQ in", 1.0f, "Output"), toggle("phase", "Phase invert", 0.0f, "Output"),
                  knob("output", "Output", -18.0f, 18.0f, 0.0f, "dB", "Output")},
                 false);
    for (api::PluginParam& p : info.params) {
        if (p.key == "high_freq") p.default_value = 2.0f;
        if (p.key.size() > 2 && p.key.compare(p.key.size() - 2, 2, "_q") == 0) p.flags |= api::kParamLogarithmic;
    }
    return info;
}

inline api::PluginInfo passiveeq() {
    return entry("passiveeq", "AS Tube EQ",
                 {knob("lf_boost", "Low boost", 0.0f, 14.0f, 0.0f, "dB", "Low"),
                  knob("lf_atten", "Low cut", 0.0f, 16.0f, 0.0f, "dB", "Low"),
                  choice("lf_freq", "Low frequency", {"20 Hz", "30 Hz", "60 Hz", "100 Hz"}, "Low"),
                  knob("hf_boost", "High boost", 0.0f, 16.0f, 0.0f, "dB", "High"),
                  knob("hf_q", "High bandwidth (Q)", 0.3f, 3.0f, 0.8f, "", "High"),
                  choice("hf_freq", "High boost frequency",
                         {"3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz"}, "High"),
                  knob("hf_atten", "High cut", 0.0f, 20.0f, 0.0f, "dB", "High cut"),
                  choice("hf_atten_freq", "High cut frequency", {"5 kHz", "10 kHz", "20 kHz"}, "High cut"),
                  choice("iron", "Iron", {"off", "on"}, "Output"),
                  knob("drive", "Drive", 0.0f, 24.0f, 6.0f, "dB", "Output"),
                  knob("output", "Output", -12.0f, 12.0f, 0.0f, "dB", "Output"),
                  toggle("mid_in", "Mid in", 1.0f, "Mid"),
                  knob("mid_lo_boost", "Mid low peak", 0.0f, 10.0f, 0.0f, "dB", "Mid"),
                  choice("mid_lo_freq", "Mid low peak frequency", {"200 Hz", "300 Hz", "500 Hz", "700 Hz", "1 kHz"}, "Mid"),
                  knob("mid_dip", "Mid dip", 0.0f, 10.0f, 0.0f, "dB", "Mid"),
                  choice("mid_dip_freq", "Mid dip frequency",
                         {"200 Hz", "300 Hz", "500 Hz", "700 Hz", "1 kHz", "1.5 kHz", "2 kHz", "3 kHz", "4 kHz", "5 kHz", "7 kHz"},
                         "Mid"),
                  knob("mid_hi_boost", "Mid high peak", 0.0f, 10.0f, 0.0f, "dB", "Mid"),
                  choice("mid_hi_freq", "Mid high peak frequency", {"1.5 kHz", "2 kHz", "3 kHz", "4 kHz", "5 kHz"}, "Mid")},
                 false);
}

inline api::PluginInfo tape() {
    return entry("tape", "AS Tape",
                 {knob("drive", "Drive", -12.0f, 24.0f, 0.0f, "dB", "Level"),
                  knob("output", "Output", -24.0f, 12.0f, 0.0f, "dB", "Level"),
                  choice("speed", "Speed", {"7.5 in/s", "15 in/s", "30 in/s"}, "Transport"),
                  choice("eq", "EQ standard", {"NAB", "IEC"}, "Transport"),
                  knob("bump", "Head bump", 0.0f, 100.0f, 50.0f, "%", "Tone"),
                  toggle("motion", "Motion", 0.0f, "Motion"), knob("wow", "Wow", 0.0f, 0.3f, 0.05f, "%", "Motion"),
                  knob("flutter", "Flutter", 0.0f, 0.2f, 0.03f, "%", "Motion"),
                  choice("quality", "Quality", {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"}, "Quality"),
                  choice("voicing", "Voicing", {"classic", "open"}, "Quality")},
                 false);
}

inline api::PluginInfo echo() {
    const std::vector<std::string> notes = {"1/64", "1/32 T", "1/32", "1/16 T", "1/32 D", "1/16", "1/8 T", "1/16 D",
                                            "1/8", "1/4 T", "1/8 D", "1/4", "1/2 T", "1/4 D", "1/2", "1/1 T",
                                            "1/2 D", "1/1"};
    return entry("delay", "AS Echo",
                 {toggle("sync", "Tempo sync", 0.0f, "Time"), knob("time_l", "Time left", 1.0f, 4000.0f, 375.0f, "ms", "Time"),
                  choice("note_l", "Note left", notes, "Time"), toggle("link", "Link right to left", 0.0f, "Time"),
                  knob("time_r", "Time right", 1.0f, 4000.0f, 500.0f, "ms", "Time"),
                  choice("note_r", "Note right", notes, "Time"), knob("tempo", "Tempo", 20.0f, 300.0f, 120.0f, "BPM", "Time"),
                  knob("feedback", "Feedback", 0.0f, 95.0f, 35.0f, "%", "Repeats"),
                  toggle("pingpong", "Ping-pong", 0.0f, "Repeats"), knob("hpf", "Feedback high-pass", 20.0f, 2000.0f, 20.0f, "Hz", "Repeats"),
                  knob("lpf", "Feedback low-pass", 1000.0f, 20000.0f, 20000.0f, "Hz", "Repeats"),
                  knob("mix", "Mix", 0.0f, 100.0f, 30.0f, "%", "Output"),
                  choice("character", "Character", {"digital", "clean", "tape"}, "Repeats"),
                  knob("wear", "Tape wear", 0.0f, 100.0f, 35.0f, "%", "Repeats"),
                  choice("quality", "Quality", {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"}, "Quality")},
                 false);
}

inline api::PluginInfo dehum() {
    api::PluginInfo info = entry("dehum", "AS De-Hum",
                 {choice("mains", "Mains", {"auto", "50 Hz", "60 Hz"}, "Mains"), knob("top", "Top", 1000.0f, 8000.0f, 8000.0f, "Hz", "Removal"),
                  knob("depth", "Depth", 0.0f, 60.0f, 30.0f, "dB", "Removal"), knob("width", "Width", 0.5f, 8.0f, 2.0f, "Hz", "Removal"),
                  knob("adapt", "Adapt", 0.3f, 10.0f, 2.0f, "s", "Control"), knob("taper", "Taper", 0.0f, 12.0f, 0.0f, "dB", "Removal"),
                  choice("mode", "Mode", {"track", "notch"}, "Mains"), toggle("hold", "Hold", 0.0f, "Control"),
                  toggle("learn", "Learn", 0.0f, "Control"), toggle("listen", "Listen", 0.0f, "Control")},
                 false);
    // The processor's own readings, after the two levels (dehum.cpp's UiHints).
    info.meters.push_back(meter("f0", "Mains frequency", api::PluginMeterKind::Other, 45.0f, 65.0f));
    info.meters.push_back(meter("harmonics", "Locked harmonics", api::PluginMeterKind::Other, 0.0f, 164.0f));
    info.meters.push_back(meter("status", "Lock status", api::PluginMeterKind::Other, 0.0f, 2.0f));
    for (uint32_t i = 0; i < info.meters.size(); ++i) info.meters[i].slot = i;
    return info;
}

// AS Drum Trigger: its ids, ranges and meters as plugins/native/drumtrigger declares them.
inline api::PluginInfo drumtrigger() {
    api::PluginInfo info = entry("drumtrigger", "AS Drum Trigger",
                 {choice("drum", "Drum", {"kick", "snare", "high tom", "mid tom", "floor tom"}, "Kit"),
                  knob("threshold", "Threshold", -60.0f, 0.0f, -24.0f, "dB", "Detect"),
                  knob("reject", "Reject", 0.0f, 100.0f, 50.0f, "%", "Detect"),
                  knob("retrigger", "Retrigger", 10.0f, 200.0f, 35.0f, "ms", "Detect"),
                  choice("key_mode", "Key", {"off", "veto", "trigger"}, "Key"),
                  knob("dynamics", "Dynamics", 0.0f, 100.0f, 60.0f, "%", "Sample"),
                  knob("ref_level", "Reference level", -40.0f, 0.0f, -10.0f, "dB", "Sample"),
                  knob("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", "Output"),
                  knob("offset", "Offset", -5.0f, 5.0f, 0.0f, "ms", "Timing"),
                  choice("polarity", "Polarity", {"+", "-"}, "Timing"),
                  knob("tune", "Tune", -12.0f, 12.0f, 0.0f, "st", "Sample"),
                  knob("length", "Length", 20.0f, 1000.0f, 1000.0f, "ms", "Sample"),
                  knob("level", "Level", -24.0f, 12.0f, 0.0f, "dB", "Sample"),
                  choice("timing", "Timing", {"live", "aligned"}, "Timing"),
                  choice("listen", "Listen", {"off", "sample", "rejected", "key"}, "Output")},
                 false);
    info.key_inputs = 1;
    // In the descriptor's order, after the input level and before the output.
    const api::PluginMeterInfo out = info.meters.back();
    info.meters.pop_back();
    for (const char* id : {"key", "hit_level", "hit_kind", "hit_count", "suggest_offset", "suggest_polarity"})
        info.meters.push_back(meter(id, id, api::PluginMeterKind::Other, -60.0f, 6.0f));
    info.meters.push_back(out);
    for (uint32_t i = 0; i < info.meters.size(); ++i) info.meters[i].slot = i;
    return info;
}

// AS Channel as a catalog entry: ids, ranges, units, tapers and labels as
// plugins/native/channel declares them.
inline api::PluginInfo channel() {
    std::vector<api::PluginParam> p;
    const auto n = [&](const char* key, float lo, float hi, float def, const char* unit) {
        p.push_back(knob(key, key, lo, hi, def, unit, ""));
    };
    const auto lg = [&](const char* key, float lo, float hi, float def, const char* unit) {
        n(key, lo, hi, def, unit);
        p.back().flags |= api::kParamLogarithmic;
    };
    const auto t = [&](const char* key, float def) { p.push_back(toggle(key, key, def, "")); };
    const auto c = [&](const char* key, std::vector<std::string> labels, float def) {
        p.push_back(choice(key, key, std::move(labels), ""));
        p.back().default_value = def;
    };
    n("input", -20, 20, 0, "dB"); c("phase", {"off", "on"}, 0);
    lg("hpf_freq", 16, 500, 16, "Hz"); lg("hpf_q", 0.5f, 3, 0.7071f, "");
    lg("lpf_freq", 3000, 18000, 18000, "Hz"); lg("lpf_q", 0.5f, 3, 0.7071f, "");
    c("filter_pos", {"path", "EQ", "key"}, 0); c("order", {"DYN>EQ", "EQ>DYN"}, 0); c("eq_type", {"A", "B"}, 0);
    t("eq_in", 1);
    n("hf_gain", -18, 18, 0, "dB"); lg("hf_freq", 1500, 16000, 8000, "Hz"); lg("hf_q", 0.5f, 4, 0.7071f, "");
    c("hf_bell", {"shelf", "bell"}, 0);
    n("hmf_gain", -18, 18, 0, "dB"); lg("hmf_freq", 600, 7000, 3000, "Hz"); lg("hmf_q", 0.5f, 4, 1, "");
    n("lmf_gain", -18, 18, 0, "dB"); lg("lmf_freq", 200, 2500, 600, "Hz"); lg("lmf_q", 0.5f, 4, 1, "");
    n("lf_gain", -18, 18, 0, "dB"); lg("lf_freq", 30, 450, 100, "Hz"); lg("lf_q", 0.5f, 4, 0.7071f, "");
    c("lf_bell", {"shelf", "bell"}, 0);
    t("comp_in", 0); lg("comp_ratio", 1, 100, 2, ""); n("comp_threshold", -40, 0, 0, "dB");
    lg("comp_release", 0.1f, 4, 0.4f, "s");
    t("comp_fast", 0); t("comp_soft", 1); t("comp_lin_release", 0); n("comp_makeup", 0, 24, 0, "dB");
    n("comp_mix", 0, 100, 100, "%");
    t("link", 1); t("gate_in", 0); n("gate_threshold", -60, 0, -40, "dB"); n("gate_range", 0, 40, 40, "dB");
    lg("gate_release", 0.1f, 4, 0.4f, "s"); c("gate_mode", {"gate", "expand"}, 1); t("gate_fast", 0);
    n("gate_hold", 0, 2, 0.02f, "s");
    n("gate_hysteresis", 0, 20, 4, "dB"); c("external_sc", {"off", "on"}, 0); c("listen", {"off", "on"}, 0);
    n("output", -20, 20, 0, "dB");
    api::PluginInfo info = entry("channel", "AS Channel", std::move(p), true);
    info.meters.insert(info.meters.begin() + 1,
                       meter("gate_gr", "Gate reduction", api::PluginMeterKind::GainReduction, 0.0f, 40.0f));
    for (uint32_t i = 0; i < info.meters.size(); ++i) info.meters[i].slot = i;
    return info;
}

// The catalog entry of a rack faceplate's processor, from the faceplate's
// own table: a parameter per control, of the control's kind. The ranges are
// placeholders (0 to 1); the keys, the kinds and the choices' labels are the
// table's, which ui_faceplates checks against the processors' sources.
inline api::PluginInfo rack_entry(const FaceRack& r) {
    std::vector<api::PluginParam> params;
    std::vector<FaceControl> all = r.controls;
    all.insert(all.end(), r.detail.begin(), r.detail.end());
    for (const FaceControl& c : all) {
        switch (c.kind) {
            case FaceControlKind::Toggle: params.push_back(toggle(c.key, c.label, 0.0f, "")); break;
            case FaceControlKind::Selector:
            case FaceControlKind::Dial: params.push_back(choice(c.key, c.label, c.marks, "")); break;
            case FaceControlKind::BigKnob:
            case FaceControlKind::SmallKnob: params.push_back(knob(c.key, c.label, 0.0f, 1.0f, 0.5f, "", "")); break;
        }
    }
    api::PluginInfo info = entry(r.native, r.name, std::move(params), r.meter);
    // The readout window's meters and the trigger bar's, as the plug-in declares them (kind Other).
    for (const char* id : {r.readout, r.bar, r.trigger}) {
        if (id[0] == '\0') continue;
        api::PluginMeterInfo m = meter(id, id, api::PluginMeterKind::Other, -60.0f, 200.0f);
        m.slot = static_cast<uint32_t>(info.meters.size());
        info.meters.push_back(std::move(m));
    }
    // And those the display windows read (FaceTunerWindow, FaceImagerWindow).
    std::vector<const char*> shown;
    if (std::string(r.curve) == "tuner") shown = {"heard", "target", "correction"};
    if (std::string(r.curve) == "imager") shown = {"correlation", "low", "mid", "high", "mono_loss"};
    if (std::string(r.curve) == "rider") shown = {"ride", "active"};
    for (const char* id : shown) {
        api::PluginMeterInfo m = meter(id, id, api::PluginMeterKind::Other, -600.0f, 600.0f);
        m.slot = static_cast<uint32_t>(info.meters.size());
        info.meters.push_back(std::move(m));
    }
    return info;
}

}  // namespace sonora::ui::facecat
