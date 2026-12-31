// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's parameter table and editor hints (ADR-0406). Ids are
// append-only. Routing switches are declicked; section switches and every
// continuous control ramp.
#include "descriptor.h"

namespace sonora::native::channel {

namespace {

const char* const kOffOn[] = {"off", "on"};
const char* const kFeeds[] = {"path", "EQ", "key"};
const char* const kOrders[] = {"DYN>EQ", "EQ>DYN"};
const char* const kTypes[] = {"A", "B"};
const char* const kShapes[] = {"shelf", "bell"};
const char* const kKnees[] = {"hard", "soft"};
const char* const kLaws[] = {"log", "linear"};
const char* const kGateModes[] = {"gate", "expand"};

// On or off as a 10 ms crossfade.
constexpr ParamInfo section(const char* id, const char* name, float def, const char* const* names = kOffOn) {
    return {id, name, Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, def, 10.0f, true, false, false, "%.0f", names, 2};
}
// A routing switch: applied at the bottom of the base's declick.
constexpr ParamInfo route(const char* id, const char* name, float def, const char* const* names, std::uint32_t n) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, static_cast<float>(n - 1), def, 0.0f,
            true, false, true, "%.0f", names, n};
}
constexpr ParamInfo hz(const char* id, const char* name, float lo, float hi, float def) {
    return {id, name, Unit::Hertz, Taper::Log, lo, hi, def, 20.0f, true, false, false, "%.0f Hz", nullptr, 0};
}
constexpr ParamInfo q(const char* id, const char* name, float lo, float hi, float def) {
    return {id, name, Unit::Q, Taper::Log, lo, hi, def, 20.0f, true, false, false, "%.2f", nullptr, 0};
}
constexpr ParamInfo db(const char* id, const char* name, float lo, float hi, float def) {
    return {id, name, Unit::Decibel, Taper::Linear, lo, hi, def, 20.0f, true, false, false, "%+.1f dB", nullptr, 0};
}
constexpr ParamInfo seconds(const char* id, const char* name, Taper taper, float lo, float hi, float def) {
    return {id, name, Unit::Seconds, taper, lo, hi, def, 20.0f, true, false, false, "%.2f s", nullptr, 0};
}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    db("input", "Input", -20.0f, 20.0f, 0.0f),
    route("phase", "Phase", 0.0f, kOffOn, 2),
    // The bottom of the travel is OFF (channel.h).
    hz("hpf_freq", "High pass", 16.0f, 500.0f, 16.0f),
    q("hpf_q", "High pass Q", 0.5f, 3.0f, 0.7071f),
    // The top of the travel is OFF.
    hz("lpf_freq", "Low pass", 3000.0f, 18000.0f, 18000.0f),
    q("lpf_q", "Low pass Q", 0.5f, 3.0f, 0.7071f),
    route("filter_pos", "Filters feed", 0.0f, kFeeds, 3),
    route("order", "Order", 0.0f, kOrders, 2),
    route("eq_type", "EQ type", 0.0f, kTypes, 2),
    section("eq_in", "EQ in", 1.0f),
    db("hf_gain", "HF gain", -18.0f, 18.0f, 0.0f),
    hz("hf_freq", "HF frequency", 1500.0f, 16000.0f, 8000.0f),
    q("hf_q", "HF Q", 0.5f, 4.0f, 0.7071f),
    route("hf_bell", "HF bell", 0.0f, kShapes, 2),
    db("hmf_gain", "HMF gain", -18.0f, 18.0f, 0.0f),
    hz("hmf_freq", "HMF frequency", 600.0f, 7000.0f, 3000.0f),
    q("hmf_q", "HMF Q", 0.5f, 4.0f, 1.0f),
    db("lmf_gain", "LMF gain", -18.0f, 18.0f, 0.0f),
    hz("lmf_freq", "LMF frequency", 200.0f, 2500.0f, 600.0f),
    q("lmf_q", "LMF Q", 0.5f, 4.0f, 1.0f),
    db("lf_gain", "LF gain", -18.0f, 18.0f, 0.0f),
    hz("lf_freq", "LF frequency", 30.0f, 450.0f, 100.0f),
    q("lf_q", "LF Q", 0.5f, 4.0f, 0.7071f),
    route("lf_bell", "LF bell", 0.0f, kShapes, 2),
    section("comp_in", "Compressor in", 0.0f),
    // 100:1 is the limiter end, drawn as infinity.
    {"comp_ratio", "Ratio", Unit::Ratio, Taper::Log, 1.0f, 100.0f, 2.0f, 20.0f, true, false, false, "%.1f:1", nullptr, 0},
    db("comp_threshold", "Compressor threshold", -40.0f, 0.0f, 0.0f),
    seconds("comp_release", "Compressor release", Taper::Log, 0.05f, 1.2f, 0.4f),
    section("comp_fast", "Compressor fast attack", 0.0f),
    section("comp_soft", "Knee", 1.0f, kKnees),
    section("comp_lin_release", "Release law", 0.0f, kLaws),
    db("comp_makeup", "Make-up", 0.0f, 24.0f, 0.0f),
    {"comp_mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    section("link", "Stereo link", 1.0f),
    section("gate_in", "Gate in", 0.0f),
    db("gate_threshold", "Gate threshold", -60.0f, 0.0f, -40.0f),
    db("gate_range", "Range", 0.0f, 40.0f, 40.0f),
    seconds("gate_release", "Gate release", Taper::Log, 0.05f, 1.2f, 0.4f),
    route("gate_mode", "Gate mode", 1.0f, kGateModes, 2),
    section("gate_fast", "Gate fast attack", 0.0f),
    seconds("gate_hold", "Hold", Taper::Linear, 0.0f, 2.0f, 0.02f),
    db("gate_hysteresis", "Hysteresis", 0.0f, 20.0f, 4.0f),
    route("external_sc", "External key", 0.0f, kOffOn, 2),
    route("listen", "Key listen", 0.0f, kOffOn, 2),
    db("output", "Output", -20.0f, 20.0f, 0.0f),
};

const MeterDecl kMeters[] = {
    {"gr", "Gain reduction", "dB", MeterKind::GainReduction, 0.0f, 20.0f},
    {"gate_gr", "Gate reduction", "dB", MeterKind::GainReduction, 0.0f, 40.0f},
    kInputMeter,
    kOutputMeter,
};
// Written by the host's control thread from the ResponseModel (response.cpp).
const CurveDecl kCurves[] = {{"response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f}};

#define SONORA_CH_HINT(id, section, widget, curve) {id, section, Widget::widget, curve}
const ParamHint kHints[] = {
    SONORA_CH_HINT("input", "Input", Knob, nullptr),
    SONORA_CH_HINT("phase", "Input", Switch, nullptr),
    SONORA_CH_HINT("hpf_freq", "Filters", Knob, "response"),
    SONORA_CH_HINT("hpf_q", "Filters", Knob, "response"),
    SONORA_CH_HINT("lpf_freq", "Filters", Knob, "response"),
    SONORA_CH_HINT("lpf_q", "Filters", Knob, "response"),
    SONORA_CH_HINT("filter_pos", "Filters", Choice, "response"),
    SONORA_CH_HINT("order", "Order", Choice, nullptr),
    SONORA_CH_HINT("eq_type", "EQ", Choice, "response"),
    SONORA_CH_HINT("eq_in", "EQ", Switch, "response"),
    SONORA_CH_HINT("hf_gain", "HF", Knob, "response"),
    SONORA_CH_HINT("hf_freq", "HF", Knob, "response"),
    SONORA_CH_HINT("hf_q", "HF", Knob, "response"),
    SONORA_CH_HINT("hf_bell", "HF", Switch, "response"),
    SONORA_CH_HINT("hmf_gain", "HMF", Knob, "response"),
    SONORA_CH_HINT("hmf_freq", "HMF", Knob, "response"),
    SONORA_CH_HINT("hmf_q", "HMF", Knob, "response"),
    SONORA_CH_HINT("lmf_gain", "LMF", Knob, "response"),
    SONORA_CH_HINT("lmf_freq", "LMF", Knob, "response"),
    SONORA_CH_HINT("lmf_q", "LMF", Knob, "response"),
    SONORA_CH_HINT("lf_gain", "LF", Knob, "response"),
    SONORA_CH_HINT("lf_freq", "LF", Knob, "response"),
    SONORA_CH_HINT("lf_q", "LF", Knob, "response"),
    SONORA_CH_HINT("lf_bell", "LF", Switch, "response"),
    SONORA_CH_HINT("comp_in", "Compressor", Switch, nullptr),
    SONORA_CH_HINT("comp_ratio", "Compressor", Knob, nullptr),
    SONORA_CH_HINT("comp_threshold", "Compressor", Knob, nullptr),
    SONORA_CH_HINT("comp_release", "Compressor", Knob, nullptr),
    SONORA_CH_HINT("comp_fast", "Compressor", Switch, nullptr),
    SONORA_CH_HINT("comp_soft", "Compressor", Switch, nullptr),
    SONORA_CH_HINT("comp_lin_release", "Compressor", Switch, nullptr),
    SONORA_CH_HINT("comp_makeup", "Compressor", Knob, nullptr),
    SONORA_CH_HINT("comp_mix", "Compressor", Knob, nullptr),
    SONORA_CH_HINT("link", "Dynamics", Switch, nullptr),
    SONORA_CH_HINT("gate_in", "Gate", Switch, nullptr),
    SONORA_CH_HINT("gate_threshold", "Gate", Knob, nullptr),
    SONORA_CH_HINT("gate_range", "Gate", Knob, nullptr),
    SONORA_CH_HINT("gate_release", "Gate", Knob, nullptr),
    SONORA_CH_HINT("gate_mode", "Gate", Choice, nullptr),
    SONORA_CH_HINT("gate_fast", "Gate", Switch, nullptr),
    SONORA_CH_HINT("gate_hold", "Gate", Knob, nullptr),
    SONORA_CH_HINT("gate_hysteresis", "Gate", Knob, nullptr),
    SONORA_CH_HINT("external_sc", "Key", Switch, nullptr),
    SONORA_CH_HINT("listen", "Key", Switch, nullptr),
    SONORA_CH_HINT("output", "Output", Knob, nullptr),
};
#undef SONORA_CH_HINT

const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, sizeof kMeters / sizeof kMeters[0], kCurves, 1};

const Descriptor kDesc = {"org.sonora.channel", "AS Channel", "EQ", 1, kParams, kParamCount, 1, 2, true};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::channel
