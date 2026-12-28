// SPDX-License-Identifier: GPL-3.0-or-later
#include "descriptor.h"

#include "sonora/native/punch.h"

namespace sonora::native::punch {

namespace {

const char* const kOffOn[] = {"off", "on"};
const char* const kRatios[] = {"1:1", "2:1", "3:1", "4:1", "6:1", "10:1 opto", "20:1", "limit", "all buttons"};
const char* const kDistortions[] = {"clean", "even", "odd"};
const char* const kQualities[] = {"eco (no latency)", "standard (4x)", "high (8x)"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"input", "Input", Unit::Decibel, Taper::Linear, -12.0f, 36.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"attack", "Attack", Unit::Milliseconds, Taper::Log, 0.05f, 50.0f, 10.0f, 20.0f, true, false, false, "%.2f ms", nullptr, 0},
    {"release", "Release", Unit::Milliseconds, Taper::Log, 50.0f, 3500.0f, 200.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    // Switches of structure (curve, colour): faded out, changed, faded in.
    {"ratio", "Ratio", Unit::Choice, Taper::Stepped, 0.0f, 8.0f, 3.0f, 0.0f, true, false, true, "%.0f", kRatios, kRatioCount},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"distortion", "Distortion", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, true, false, true, "%.0f", kDistortions, 3},
    {"sc_hpf", "Detector high-pass 100 Hz", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 10.0f, true, false, false, "%.0f", kOffOn, 2},
    {"link", "Stereo link", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 20.0f, true, false, false, "%.0f", kOffOn, 2},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"external_sc", "External key", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, true, false, "%.0f", kQualities, 3},
};

const Descriptor kDesc = {"org.sonora.punch", "AS Punch", "Dynamics", 1, kParams, kParamCount, 1, 2, true};

const MeterDecl kMeters[] = {kGainReductionMeter, kInputMeter, kOutputMeter};
// Written by the host's control thread from the ResponseModel, not process().
const CurveDecl kCurves[] = {{"transfer", "Transfer curve", "dB", "dB", 128, false, -60.0f, 0.0f, -60.0f, 12.0f}};
const ParamHint kHints[] = {
    {"input", "Level", Widget::Knob, "transfer"},
    {"output", "Level", Widget::Knob, "transfer"},
    {"attack", "Timing", Widget::Knob, nullptr},
    {"release", "Timing", Widget::Knob, nullptr},
    {"ratio", "Ratio", Widget::Choice, "transfer"},
    {"distortion", "Colour", Widget::Choice, nullptr},
    {"sc_hpf", "Side-chain", Widget::Switch, nullptr},
    {"external_sc", "Side-chain", Widget::Switch, nullptr},
    {"link", "Stereo", Widget::Switch, nullptr},
    {"mix", "Stereo", Widget::Knob, "transfer"},
    {"quality", "Quality", Widget::Choice, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 3, kCurves, 1};

}  // namespace

const Descriptor& descriptor_table() noexcept { return kDesc; }
const UiHints& hints_table() noexcept { return kUi; }

}  // namespace sonora::native::punch
