// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Spring's parameter table and editor hints (ADR-0412). Ids are
// append-only.
#include "descriptor.h"

namespace sonora::native::spring {

namespace {

const char* const kTanks[] = {"studio", "amp"};
const char* const kOffOn[] = {"off", "on"};

// The tank is a structure: the base fades out, the springs are rebuilt, and
// it fades back. The pre-delay cross-fades its own two taps (spring.cpp).
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"tank", "Tank", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kTanks, 2},
    {"decay", "Decay", Unit::Seconds, Taper::Log, 1.0f, 4.5f, 2.2f, 20.0f, true, false, false, "%.2f s", nullptr, 0},
    {"predelay", "Pre-delay", Unit::Milliseconds, Taper::Linear, 0.0f, 200.0f, 0.0f, 0.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"low_cut", "Low cut", Unit::Hertz, Taper::Log, 20.0f, 1000.0f, 120.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"bass", "Bass", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"treble", "Treble", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"width", "Width", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 25.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"limiter", "Limiter", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 20.0f, true, false, false, "%.0f", kOffOn, 2},
};

const MeterDecl kMeters[kMeterCount] = {kGainReductionMeter, kInputMeter, kOutputMeter};

const ParamHint kHints[] = {
    {"tank", "Tank", Widget::Choice, nullptr},
    {"decay", "Tank", Widget::Knob, nullptr},
    {"predelay", "Tank", Widget::Knob, nullptr},
    {"low_cut", "Tone", Widget::Knob, nullptr},
    {"bass", "Tone", Widget::Knob, nullptr},
    {"treble", "Tone", Widget::Knob, nullptr},
    {"width", "Output", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, nullptr},
    {"limiter", "Output", Widget::Toggle, nullptr},
};

const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, nullptr, 0};

const Descriptor kDesc = {"org.sonora.spring", "AS Spring", "Reverb", 1, kParams, kParamCount, 1, 2, false};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::spring
