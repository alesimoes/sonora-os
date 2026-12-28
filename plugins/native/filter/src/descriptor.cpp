// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Filter's parameter table (append-only) and what its editor draws.
#include "descriptor.h"

#include "sonora/native/filter.h"

namespace sonora::native::ladder {

namespace {

const char* const kPoleChoices[] = {"2", "4"};
const char* const kSpeeds[] = {"smooth", "fast"};
// "off" runs the ladder at the host rate: no latency, the owner's default for
// every processor. The others oversample and report the delay.
const char* const kQualities[] = {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    // 50 Hz to 12.8 kHz: eight octaves.
    {"cutoff", "Cutoff", Unit::Hertz, Taper::Log, 50.0f, 12800.0f, 1000.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"resonance", "Resonance", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 20.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"poles", "Poles", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, false, true, "%.0f", kPoleChoices, 2},
    {"env_amount", "Envelope amount (octaves)", Unit::Octaves, Taper::Linear, -5.0f, 5.0f, 0.0f, 20.0f, true, false, false, "%+.2f oct", nullptr, 0},
    {"env_sens", "Envelope sensitivity", Unit::Decibel, Taper::Linear, 0.0f, 36.0f, 12.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"response", "Envelope response", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kSpeeds, 2},
    {"drive", "Drive", Unit::Decibel, Taper::Linear, 0.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 3.0f, 0.0f, false, true, false, "%.0f", kQualities, 4},
};

const MeterDecl kMeters[] = {
    {"in", "Input", "dB", MeterKind::InputLevel, -60.0f, 0.0f},
    {"out", "Output", "dB", MeterKind::OutputLevel, -60.0f, 0.0f},
};
const CurveDecl kCurves[] = {{"response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -36.0f, 24.0f}};
const ParamHint kHints[] = {
    {"cutoff", "Filter", Widget::Knob, "response"},
    {"resonance", "Filter", Widget::Knob, "response"},
    {"poles", "Filter", Widget::Choice, "response"},
    {"env_amount", "Envelope", Widget::Knob, nullptr},
    {"env_sens", "Envelope", Widget::Knob, nullptr},
    {"response", "Envelope", Widget::Choice, nullptr},
    {"drive", "Output", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, "response"},
    {"output", "Output", Widget::Knob, "response"},
    {"quality", "Output", Widget::Choice, nullptr},
};

}  // namespace

const Descriptor kDescriptor = {"org.sonora.filter", "AS Filter", "Filter", 1, kParams, kParamCount, 1, 2, false};
const UiHints kUiHints = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 1};

}  // namespace sonora::native::ladder
