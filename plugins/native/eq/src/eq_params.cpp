// SPDX-License-Identifier: GPL-3.0-or-later
//
// The EQ's tables: its parameters (append-only) and what an editor draws
// from them (ui_hints.h).
#include "eq_bands.h"
#include "sonora/native/eq.h"

namespace sonora::native {

namespace {

using namespace eq;

const char* const kOffOn[] = {"off", "on"};
const char* const kModes[] = {"zero latency", "analog matched (2x)"};
const char* const kTypeNames[] = {"bell", "low shelf", "high shelf", "notch"};
const char* const kPlaceNames[] = {"stereo", "mid", "side"};
const char* const kSlopeNames[] = {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct"};

// On/off is a 10 ms crossfade, frequencies, gains and Qs ramp over 20 ms:
// long enough that a full-range sweep at block rate leaves no step above
// -60 dBFS (the zipper check), short enough to follow automation.
constexpr ParamInfo toggle(const char* id, const char* name, float def) {
    return {id, name, Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, def, 10.0f, true, false, false, "%.0f", kOffOn, 2};
}
constexpr ParamInfo freq(const char* id, const char* name, float lo, float hi, float def) {
    return {id, name, Unit::Hertz, Taper::Log, lo, hi, def, 20.0f, true, false, false, "%.0f Hz", nullptr, 0};
}
constexpr ParamInfo gain(const char* id, const char* name) {
    return {id, name, Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0};
}
constexpr ParamInfo qual(const char* id, const char* name, float lo, float hi, float def) {
    return {id, name, Unit::Q, Taper::Log, lo, hi, def, 20.0f, true, false, false, "%.2f", nullptr, 0};
}
constexpr ParamInfo slope(const char* id, const char* name) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, 5.0f, 1.0f, 0.0f, false, false, true, "%.0f", kSlopeNames, 6};
}
// The band's structure (ADR-0396): switched at the bottom of a declick.
constexpr ParamInfo type(const char* id, const char* name, float def) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, 3.0f, def, 0.0f, false, false, true, "%.0f", kTypeNames, 4};
}
constexpr ParamInfo place(const char* id, const char* name) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, false, true, "%.0f", kPlaceNames, 3};
}
// Not automatable: it is for the ears of whoever sets the band.
constexpr ParamInfo listen(const char* id, const char* name) {
    return {id, name, Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 10.0f, false, false, false, "%.0f", kOffOn, 2};
}
constexpr ParamInfo threshold(const char* id, const char* name) {
    return {id, name, Unit::Decibel, Taper::Linear, -80.0f, 0.0f, -30.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0};
}
constexpr ParamInfo millis(const char* id, const char* name, float lo, float hi, float def, const char* format) {
    return {id, name, Unit::Milliseconds, Taper::Log, lo, hi, def, 20.0f, true, false, false, format, nullptr, 0};
}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kModes, 2},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    toggle("hpf_on", "High-pass", 0.0f),
    freq("hpf_freq", "High-pass frequency", 10.0f, 2000.0f, 80.0f),
    slope("hpf_slope", "High-pass slope"),
    toggle("lpf_on", "Low-pass", 0.0f),
    freq("lpf_freq", "Low-pass frequency", 1000.0f, 22000.0f, 18000.0f),
    slope("lpf_slope", "Low-pass slope"),
    toggle("low_shelf_on", "Low shelf", 1.0f),
    freq("low_shelf_freq", "Low shelf frequency", 20.0f, 2000.0f, 100.0f),
    gain("low_shelf_gain", "Low shelf gain"),
    qual("low_shelf_q", "Low shelf Q", 0.5f, 1.5f, 0.7071f),
    toggle("high_shelf_on", "High shelf", 1.0f),
    freq("high_shelf_freq", "High shelf frequency", 1000.0f, 20000.0f, 10000.0f),
    gain("high_shelf_gain", "High shelf gain"),
    qual("high_shelf_q", "High shelf Q", 0.5f, 1.5f, 0.7071f),
    toggle("bell1_on", "Bell 1", 1.0f),
    freq("bell1_freq", "Bell 1 frequency", 20.0f, 20000.0f, 250.0f),
    gain("bell1_gain", "Bell 1 gain"),
    qual("bell1_q", "Bell 1 Q", 0.1f, 18.0f, 1.0f),
    toggle("bell2_on", "Bell 2", 1.0f),
    freq("bell2_freq", "Bell 2 frequency", 20.0f, 20000.0f, 1000.0f),
    gain("bell2_gain", "Bell 2 gain"),
    qual("bell2_q", "Bell 2 Q", 0.1f, 18.0f, 1.0f),
    toggle("bell3_on", "Bell 3", 1.0f),
    freq("bell3_freq", "Bell 3 frequency", 20.0f, 20000.0f, 3000.0f),
    gain("bell3_gain", "Bell 3 gain"),
    qual("bell3_q", "Bell 3 Q", 0.1f, 18.0f, 1.0f),
    toggle("bell4_on", "Bell 4", 1.0f),
    freq("bell4_freq", "Bell 4 frequency", 20.0f, 20000.0f, 8000.0f),
    gain("bell4_gain", "Bell 4 gain"),
    qual("bell4_q", "Bell 4 Q", 0.1f, 18.0f, 1.0f),
    // Appended with ADR-0396: every default is what the EQ did before.
    type("low_shelf_type", "Low shelf type", 1.0f),
    place("low_shelf_place", "Low shelf placement"),
    gain("low_shelf_range", "Low shelf dynamic range"),
    threshold("low_shelf_threshold", "Low shelf threshold"),
    millis("low_shelf_attack", "Low shelf attack", 0.5f, 200.0f, 10.0f, "%.1f ms"),
    millis("low_shelf_release", "Low shelf release", 5.0f, 2000.0f, 150.0f, "%.0f ms"),
    listen("low_shelf_listen", "Low shelf listen"),
    type("high_shelf_type", "High shelf type", 2.0f),
    place("high_shelf_place", "High shelf placement"),
    gain("high_shelf_range", "High shelf dynamic range"),
    threshold("high_shelf_threshold", "High shelf threshold"),
    millis("high_shelf_attack", "High shelf attack", 0.5f, 200.0f, 10.0f, "%.1f ms"),
    millis("high_shelf_release", "High shelf release", 5.0f, 2000.0f, 150.0f, "%.0f ms"),
    listen("high_shelf_listen", "High shelf listen"),
    type("bell1_type", "Bell 1 type", 0.0f),
    place("bell1_place", "Bell 1 placement"),
    gain("bell1_range", "Bell 1 dynamic range"),
    threshold("bell1_threshold", "Bell 1 threshold"),
    millis("bell1_attack", "Bell 1 attack", 0.5f, 200.0f, 10.0f, "%.1f ms"),
    millis("bell1_release", "Bell 1 release", 5.0f, 2000.0f, 150.0f, "%.0f ms"),
    listen("bell1_listen", "Bell 1 listen"),
    type("bell2_type", "Bell 2 type", 0.0f),
    place("bell2_place", "Bell 2 placement"),
    gain("bell2_range", "Bell 2 dynamic range"),
    threshold("bell2_threshold", "Bell 2 threshold"),
    millis("bell2_attack", "Bell 2 attack", 0.5f, 200.0f, 10.0f, "%.1f ms"),
    millis("bell2_release", "Bell 2 release", 5.0f, 2000.0f, 150.0f, "%.0f ms"),
    listen("bell2_listen", "Bell 2 listen"),
    type("bell3_type", "Bell 3 type", 0.0f),
    place("bell3_place", "Bell 3 placement"),
    gain("bell3_range", "Bell 3 dynamic range"),
    threshold("bell3_threshold", "Bell 3 threshold"),
    millis("bell3_attack", "Bell 3 attack", 0.5f, 200.0f, 10.0f, "%.1f ms"),
    millis("bell3_release", "Bell 3 release", 5.0f, 2000.0f, 150.0f, "%.0f ms"),
    listen("bell3_listen", "Bell 3 listen"),
    type("bell4_type", "Bell 4 type", 0.0f),
    place("bell4_place", "Bell 4 placement"),
    gain("bell4_range", "Bell 4 dynamic range"),
    threshold("bell4_threshold", "Bell 4 threshold"),
    millis("bell4_attack", "Bell 4 attack", 0.5f, 200.0f, 10.0f, "%.1f ms"),
    millis("bell4_release", "Bell 4 release", 5.0f, 2000.0f, 150.0f, "%.0f ms"),
    listen("bell4_listen", "Bell 4 listen"),
    place("hpf_place", "High-pass placement"),
    listen("hpf_listen", "High-pass listen"),
    place("lpf_place", "Low-pass placement"),
    listen("lpf_listen", "Low-pass listen"),
};

const Descriptor kDesc = {"org.sonora.eq", "AS EQ", "EQ", 1, kParams, kParamCount, 1, 2, false};

// What an editor draws (ui_hints.h): sections per band, level meters and the
// magnitude response of the whole EQ, which every band's controls shape.
constexpr std::uint32_t kCurvePoints = 128;
constexpr float kCurveFmin = 20.0f, kCurveFmax = 20000.0f;
constexpr float kCurveDbMin = -24.0f, kCurveDbMax = 24.0f;
// After the levels, how far each dynamic band stands from its set gain now
// (kDynMeterSlot + gain band): published once the band has been dynamic.
constexpr MeterDecl moved(const char* id, const char* name) {
    return {id, name, "dB", MeterKind::Other, -24.0f, 24.0f};
}
// Then the level of the band's region (kLevelMeterSlot + gain band), over the
// range of its threshold control, so the two sit on one scale.
constexpr MeterDecl level(const char* id, const char* name) {
    return {id, name, "dB", MeterKind::Other, -80.0f, 0.0f};
}
const MeterDecl kMeters[] = {
    kInputMeter,
    kOutputMeter,
    moved("low_shelf_dyn", "Low shelf dynamic"),
    moved("high_shelf_dyn", "High shelf dynamic"),
    moved("bell1_dyn", "Bell 1 dynamic"),
    moved("bell2_dyn", "Bell 2 dynamic"),
    moved("bell3_dyn", "Bell 3 dynamic"),
    moved("bell4_dyn", "Bell 4 dynamic"),
    level("low_shelf_level", "Low shelf level"),
    level("high_shelf_level", "High shelf level"),
    level("bell1_level", "Bell 1 level"),
    level("bell2_level", "Bell 2 level"),
    level("bell3_level", "Bell 3 level"),
    level("bell4_level", "Bell 4 level"),
};
// Slot 0 the whole response, slot 1 the selected band; the host's control
// thread writes both from the ResponseModel (eq_response.cpp), never process().
const CurveDecl kCurves[] = {{"response", "Frequency response", "Hz", "dB", kCurvePoints, true, kCurveFmin,
                              kCurveFmax, kCurveDbMin, kCurveDbMax},
                             {"band", "Selected band", "Hz", "dB", kCurvePoints, true, kCurveFmin, kCurveFmax,
                              kCurveDbMin, kCurveDbMax}};
const ParamHint kHints[] = {
    {"mode", "Output", Widget::Choice, nullptr},
    {"output", "Output", Widget::Knob, "response"},
    {"hpf_on", "High-pass", Widget::Switch, "response"},
    {"hpf_freq", "High-pass", Widget::Knob, "response"},
    {"hpf_slope", "High-pass", Widget::Choice, "response"},
    {"lpf_on", "Low-pass", Widget::Switch, "response"},
    {"lpf_freq", "Low-pass", Widget::Knob, "response"},
    {"lpf_slope", "Low-pass", Widget::Choice, "response"},
    {"low_shelf_on", "Low shelf", Widget::Switch, "response"},
    {"low_shelf_freq", "Low shelf", Widget::Knob, "response"},
    {"low_shelf_gain", "Low shelf", Widget::Knob, "response"},
    {"low_shelf_q", "Low shelf", Widget::Knob, "response"},
    {"high_shelf_on", "High shelf", Widget::Switch, "response"},
    {"high_shelf_freq", "High shelf", Widget::Knob, "response"},
    {"high_shelf_gain", "High shelf", Widget::Knob, "response"},
    {"high_shelf_q", "High shelf", Widget::Knob, "response"},
    {"bell1_on", "Bell 1", Widget::Switch, "response"},
    {"bell1_freq", "Bell 1", Widget::Knob, "response"},
    {"bell1_gain", "Bell 1", Widget::Knob, "response"},
    {"bell1_q", "Bell 1", Widget::Knob, "response"},
    {"bell2_on", "Bell 2", Widget::Switch, "response"},
    {"bell2_freq", "Bell 2", Widget::Knob, "response"},
    {"bell2_gain", "Bell 2", Widget::Knob, "response"},
    {"bell2_q", "Bell 2", Widget::Knob, "response"},
    {"bell3_on", "Bell 3", Widget::Switch, "response"},
    {"bell3_freq", "Bell 3", Widget::Knob, "response"},
    {"bell3_gain", "Bell 3", Widget::Knob, "response"},
    {"bell3_q", "Bell 3", Widget::Knob, "response"},
    {"bell4_on", "Bell 4", Widget::Switch, "response"},
    {"bell4_freq", "Bell 4", Widget::Knob, "response"},
    {"bell4_gain", "Bell 4", Widget::Knob, "response"},
    {"bell4_q", "Bell 4", Widget::Knob, "response"},
    {"low_shelf_type", "Low shelf", Widget::Choice, "response"},
    {"low_shelf_place", "Low shelf", Widget::Choice, nullptr},
    {"low_shelf_range", "Low shelf", Widget::Knob, nullptr},
    {"low_shelf_threshold", "Low shelf", Widget::Knob, nullptr},
    {"low_shelf_attack", "Low shelf", Widget::Knob, nullptr},
    {"low_shelf_release", "Low shelf", Widget::Knob, nullptr},
    {"low_shelf_listen", "Low shelf", Widget::Switch, nullptr},
    {"high_shelf_type", "High shelf", Widget::Choice, "response"},
    {"high_shelf_place", "High shelf", Widget::Choice, nullptr},
    {"high_shelf_range", "High shelf", Widget::Knob, nullptr},
    {"high_shelf_threshold", "High shelf", Widget::Knob, nullptr},
    {"high_shelf_attack", "High shelf", Widget::Knob, nullptr},
    {"high_shelf_release", "High shelf", Widget::Knob, nullptr},
    {"high_shelf_listen", "High shelf", Widget::Switch, nullptr},
    {"bell1_type", "Bell 1", Widget::Choice, "response"},
    {"bell1_place", "Bell 1", Widget::Choice, nullptr},
    {"bell1_range", "Bell 1", Widget::Knob, nullptr},
    {"bell1_threshold", "Bell 1", Widget::Knob, nullptr},
    {"bell1_attack", "Bell 1", Widget::Knob, nullptr},
    {"bell1_release", "Bell 1", Widget::Knob, nullptr},
    {"bell1_listen", "Bell 1", Widget::Switch, nullptr},
    {"bell2_type", "Bell 2", Widget::Choice, "response"},
    {"bell2_place", "Bell 2", Widget::Choice, nullptr},
    {"bell2_range", "Bell 2", Widget::Knob, nullptr},
    {"bell2_threshold", "Bell 2", Widget::Knob, nullptr},
    {"bell2_attack", "Bell 2", Widget::Knob, nullptr},
    {"bell2_release", "Bell 2", Widget::Knob, nullptr},
    {"bell2_listen", "Bell 2", Widget::Switch, nullptr},
    {"bell3_type", "Bell 3", Widget::Choice, "response"},
    {"bell3_place", "Bell 3", Widget::Choice, nullptr},
    {"bell3_range", "Bell 3", Widget::Knob, nullptr},
    {"bell3_threshold", "Bell 3", Widget::Knob, nullptr},
    {"bell3_attack", "Bell 3", Widget::Knob, nullptr},
    {"bell3_release", "Bell 3", Widget::Knob, nullptr},
    {"bell3_listen", "Bell 3", Widget::Switch, nullptr},
    {"bell4_type", "Bell 4", Widget::Choice, "response"},
    {"bell4_place", "Bell 4", Widget::Choice, nullptr},
    {"bell4_range", "Bell 4", Widget::Knob, nullptr},
    {"bell4_threshold", "Bell 4", Widget::Knob, nullptr},
    {"bell4_attack", "Bell 4", Widget::Knob, nullptr},
    {"bell4_release", "Bell 4", Widget::Knob, nullptr},
    {"bell4_listen", "Bell 4", Widget::Switch, nullptr},
    {"hpf_place", "High-pass", Widget::Choice, nullptr},
    {"hpf_listen", "High-pass", Widget::Switch, nullptr},
    {"lpf_place", "Low-pass", Widget::Choice, nullptr},
    {"lpf_listen", "Low-pass", Widget::Switch, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, sizeof kMeters / sizeof kMeters[0], kCurves, 2};

}  // namespace

const Descriptor& eq_descriptor() { return kDesc; }
const UiHints* eqdsp::ui_hints() noexcept { return &kUi; }

}  // namespace sonora::native
