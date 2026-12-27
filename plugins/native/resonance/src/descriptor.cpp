// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Resonance's parameter table and editor hints (ADR-0397). Ids are
// append-only. The defaults are for the top end of a mix, a cymbal bus or a
// voice: from 1 kHz up, 9 dB at most.
#include "descriptor.h"

namespace sonora::native::resonance {

namespace {

const char* const kModes[] = {"linked", "mid/side", "mid", "side"};
const char* const kListens[] = {"off", "delta"};

// The two choices are read once a frame and the frames cross-fade into each
// other (overlap-add), so neither needs the base's fade to silence.
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"depth", "Depth", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 70.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"sharpness", "Sharpness", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"detect", "Detect", Unit::Decibel, Taper::Linear, 0.0f, 12.0f, 4.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"max_cut", "Max cut", Unit::Decibel, Taper::Linear, 0.0f, 24.0f, 9.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"attack", "Attack", Unit::Milliseconds, Taper::Log, 5.0f, 200.0f, 10.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"release", "Release", Unit::Milliseconds, Taper::Log, 20.0f, 1000.0f, 120.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"low", "Low limit", Unit::Hertz, Taper::Log, 20.0f, 10000.0f, 1000.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"high", "High limit", Unit::Hertz, Taper::Log, 1000.0f, 20000.0f, 16000.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"mode", "Stereo", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 0.0f, 0.0f, false, false, false, "%.0f", kModes, 4},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"listen", "Listen", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kListens, 2},
};

const MeterDecl kMeters[kMeterCount] = {kGainReductionMeter, kInputMeter, kOutputMeter};
const CurveDecl kCurves[kCurveCount] = {
    {"reduction", "Reduction (stereo or mid)", "Hz", "dB", kCurvePoints, true, 20.0f, 20000.0f, -24.0f, 0.0f},
    {"reduction_side", "Reduction (side)", "Hz", "dB", kCurvePoints, true, 20.0f, 20000.0f, -24.0f, 0.0f},
};

const ParamHint kHints[] = {
    {"depth", "Suppress", Widget::Knob, "reduction"},
    {"sharpness", "Suppress", Widget::Knob, "reduction"},
    {"detect", "Suppress", Widget::Knob, "reduction"},
    {"max_cut", "Suppress", Widget::Knob, "reduction"},
    {"attack", "Speed", Widget::Knob, nullptr},
    {"release", "Speed", Widget::Knob, nullptr},
    {"low", "Range", Widget::Knob, "reduction"},
    {"high", "Range", Widget::Knob, "reduction"},
    {"mode", "Output", Widget::Choice, nullptr},
    {"mix", "Output", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, nullptr},
    {"listen", "Output", Widget::Choice, nullptr},
};

const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, kCurves, kCurveCount};

const Descriptor kDesc = {"org.sonora.resonance", "AS Resonance", "EQ", 1, kParams, kParamCount, 1, 2, false};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::resonance
