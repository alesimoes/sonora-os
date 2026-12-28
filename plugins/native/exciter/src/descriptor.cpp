// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Exciter's parameter table and editor hints (ADR-0411). Ids are
// append-only. The default adds a little top to a voice or a mix; the low side
// starts silent.
#include "descriptor.h"

#include "sonora/native/exciter.h"

namespace sonora::native::exciter {

namespace {

const char* const kListens[] = {"off", "added"};
const char* const kQualities[] = {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"};

// Listen has no declick: the processor ramps the dry signal itself, because a
// bounce must ignore the switch from its first sample.
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"high_tune", "High tune", Unit::Hertz, Taper::Log, 600.0f, 5000.0f, 2500.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"high_drive", "High drive", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 40.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"high_mix", "High mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 25.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"low_tune", "Low tune", Unit::Hertz, Taper::Log, 50.0f, 200.0f, 90.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"low_drive", "Low drive", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 40.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"low_mix", "Low mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 0.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"listen", "Listen", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kListens, 2},
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 3.0f, 0.0f, false, true, false, "%.0f", kQualities, 4},
};

const MeterDecl kMeters[kMeterCount] = {
    kInputMeter, kOutputMeter, {"added", "Added", "dBFS", MeterKind::Other, -60.0f, 0.0f}};

const ParamHint kHints[] = {
    {"high_tune", "High", Widget::Knob, nullptr},
    {"high_drive", "High", Widget::Knob, nullptr},
    {"high_mix", "High", Widget::Knob, nullptr},
    {"low_tune", "Low", Widget::Knob, nullptr},
    {"low_drive", "Low", Widget::Knob, nullptr},
    {"low_mix", "Low", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, nullptr},
    {"listen", "Output", Widget::Choice, nullptr},
    {"quality", "Output", Widget::Choice, nullptr},
};

const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, nullptr, 0};

const Descriptor kDesc = {"org.sonora.exciter", "AS Exciter", "Distortion", 1, kParams, kParamCount, 1, 2, false};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::exciter
