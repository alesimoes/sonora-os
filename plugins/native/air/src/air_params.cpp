// SPDX-License-Identifier: GPL-3.0-or-later
#include "air_params.h"

#include "sonora/native/param.h"

namespace sonora::native::air {

namespace {

const char* const kAirNames[] = {"2.5 kHz", "5 kHz", "10 kHz", "15 kHz", "20 kHz", "40 kHz"};
const char* const kLawNames[] = {"Classic", "Manual"};

constexpr ParamInfo db_knob(const char* id, const char* name, float lo, float hi) {
    return {id, name, Unit::Decibel, Taper::Linear, lo, hi, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0};
}
constexpr ParamInfo law(const char* id, const char* name) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 20.0f, true, false, false, "%.0f", kLawNames, 2};
}
constexpr ParamInfo q_knob(const char* id, const char* name, float hi) {
    return {id, name, Unit::Q, Taper::Log, 0.3f, hi, 0.6f, 20.0f, true, false, false, "%.2f", nullptr, 0};
}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    db_knob("g10", "10 Hz", -4.5f, 15.0f),
    db_knob("g40", "40 Hz", -4.5f, 15.0f),
    db_knob("g160", "160 Hz", -4.5f, 15.0f),
    db_knob("g650", "650 Hz", -4.5f, 15.0f),
    db_knob("g2k5", "2.5 kHz shelf", -4.5f, 15.0f),
    db_knob("g_air", "Air", 0.0f, 15.0f),
    // The corner glides in the processor, so no smoothing of the step itself.
    {"air_freq", "Air frequency", Unit::Choice, Taper::Stepped, 0.0f, kAirFreqCount - 1, 2.0f, 0.0f, true, false,
     false, "%.0f", kAirNames, kAirFreqCount},
    law("low_q_law", "Low Q law"),
    q_knob("low_q", "Low Q", 3.0f),
    law("high_q_law", "High Q law"),
    q_knob("high_q", "High Q", 1.4f),
    db_knob("output", "Output", -12.0f, 12.0f),
};

const Descriptor kDesc = {"org.sonora.air", "AS Air", "EQ", 1, kParams, kParamCount, 1, 2, false};

const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[] = {
    {"response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f},
    {"band", "Selected section", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f}};
const ParamHint kHints[] = {
    {"g10", "Low", Widget::Knob, "response"},
    {"g40", "Low", Widget::Knob, "response"},
    {"g160", "Low", Widget::Knob, "response"},
    {"g650", "Low", Widget::Knob, "response"},
    {"low_q_law", "Low", Widget::Choice, "response"},
    {"low_q", "Low", Widget::Knob, "response"},
    {"g2k5", "High", Widget::Knob, "response"},
    {"g_air", "High", Widget::Knob, "response"},
    {"air_freq", "High", Widget::Choice, "response"},
    {"high_q_law", "High", Widget::Choice, "response"},
    {"high_q", "High", Widget::Knob, "response"},
    {"output", "Output", Widget::Knob, "response"},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

}  // namespace

const Descriptor& descriptor_table() noexcept { return kDesc; }
const UiHints& ui_table() noexcept { return kUi; }

}  // namespace sonora::native::air
