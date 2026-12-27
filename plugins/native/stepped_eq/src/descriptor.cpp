// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stepped EQ's parameter table and editor hints (ADR-0408). Ids are
// append-only. A frequency or Q switch turned while audio runs glides, so it
// needs no fade; shelf and peak are two structures, so that switch is
// declicked.
#include "descriptor.h"

#include "sonora/native/stepped_eq.h"

namespace sonora::native::stepped_eq {

namespace {

const char* const kLow[] = {"30 Hz", "40 Hz", "60 Hz", "100 Hz", "200 Hz", "300 Hz", "400 Hz"};
const char* const kLowMid[] = {"80 Hz", "150 Hz", "200 Hz", "300 Hz", "500 Hz", "700 Hz", "1 kHz"};
const char* const kHighMid[] = {"800 Hz", "1.5 kHz", "2.5 kHz", "3.5 kHz", "5 kHz", "8 kHz", "10 kHz"};
const char* const kHigh[] = {"2.5 kHz", "5 kHz", "7 kHz", "10 kHz", "12 kHz", "15 kHz", "20 kHz"};
const char* const kShapes[] = {"shelf", "peak"};
const char* const kQs[] = {"auto", "0.5", "1", "2", "3"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"low_freq", "Low frequency", Unit::Choice, Taper::Stepped, 0.0f, 6.0f, 3.0f, 0.0f, true, false, false, "%.0f", kLow, 7},
    {"low_gain", "Low gain", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"low_shape", "Low shape", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f", kShapes, 2},
    {"low_q", "Low Q", Unit::Choice, Taper::Stepped, 0.0f, 4.0f, 0.0f, 0.0f, true, false, false, "%.0f", kQs, 5},
    {"lowmid_freq", "Low mid frequency", Unit::Choice, Taper::Stepped, 0.0f, 6.0f, 3.0f, 0.0f, true, false, false, "%.0f", kLowMid, 7},
    {"lowmid_gain", "Low mid gain", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"highmid_freq", "High mid frequency", Unit::Choice, Taper::Stepped, 0.0f, 6.0f, 3.0f, 0.0f, true, false, false, "%.0f", kHighMid, 7},
    {"highmid_gain", "High mid gain", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"high_freq", "High frequency", Unit::Choice, Taper::Stepped, 0.0f, 6.0f, 3.0f, 0.0f, true, false, false, "%.0f", kHigh, 7},
    {"high_gain", "High gain", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"high_shape", "High shape", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f", kShapes, 2},
    {"high_q", "High Q", Unit::Choice, Taper::Stepped, 0.0f, 4.0f, 0.0f, 0.0f, true, false, false, "%.0f", kQs, 5},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
};

const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[] = {
    {"response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -18.0f, 18.0f},
    {"band", "Selected band", "Hz", "dB", 128, true, 20.0f, 20000.0f, -18.0f, 18.0f}};

const ParamHint kHints[] = {
    {"low_freq", "Low", Widget::Choice, "response"},
    {"low_gain", "Low", Widget::Knob, "response"},
    {"low_shape", "Low", Widget::Choice, "response"},
    {"low_q", "Low", Widget::Choice, "response"},
    {"lowmid_freq", "Low mid", Widget::Choice, "response"},
    {"lowmid_gain", "Low mid", Widget::Knob, "response"},
    {"highmid_freq", "High mid", Widget::Choice, "response"},
    {"highmid_gain", "High mid", Widget::Knob, "response"},
    {"high_freq", "High", Widget::Choice, "response"},
    {"high_gain", "High", Widget::Knob, "response"},
    {"high_shape", "High", Widget::Choice, "response"},
    {"high_q", "High", Widget::Choice, "response"},
    {"output", "Output", Widget::Knob, "response"},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

const Descriptor kDesc = {"org.sonora.stepped_eq", "AS Stepped EQ", "EQ", 1, kParams, kParamCount, 1, 2, false};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::stepped_eq
