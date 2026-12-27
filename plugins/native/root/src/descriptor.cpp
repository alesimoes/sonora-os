// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root's parameter table and editor hints (ADR-0413). Ids are append-only.
// The default note is 0: a new instance adds nothing until it has a map. Mode,
// boost, focus, glide and no tail are the owner's choice in a blind listening
// round (ADR-0413 section 5), where a tail as loud as the boost was too much,
// so its amount starts well under it; Limit's default stays out of their way.
#include "descriptor.h"

#include "sonora/native/root.h"

namespace sonora::native::root {

namespace {

const char* const kModes[] = {"enhance", "generate"};
const char* const kTailModes[] = {"without_tail", "with_tail"};
const char* const kListens[] = {"off", "added"};

// `note` is linear, not log, because its range holds 0. `listen` has no
// declick, nor has `tail_mode`: the processor fades them itself, and a bounce must
// ignore `listen` from its first sample.
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"note", "Note", Unit::Hertz, Taper::Linear, 0.0f, kHighestNoteHz, 0.0f, 1.0f, true, false, false, "%.1f Hz", nullptr, 0},
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kModes, 2},
    {"boost", "Boost", Unit::Decibel, Taper::Linear, 0.0f, 12.0f, 6.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"focus", "Focus", Unit::Q, Taper::Log, 1.0f, 8.0f, 4.0f, 20.0f, true, false, false, "%.1f", nullptr, 0},
    {"level", "Tone level", Unit::Decibel, Taper::Linear, -36.0f, 0.0f, -14.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"glide", "Glide", Unit::Milliseconds, Taper::Log, 5.0f, 100.0f, 25.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"tail_mode", "Boost mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kTailModes, 2},
    {"tail", "Tail", Unit::Milliseconds, Taper::Linear, 50.0f, 800.0f, 250.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"tail_amount", "Tail amount", Unit::Decibel, Taper::Linear, -30.0f, 0.0f, -14.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"limit", "Limit", Unit::Decibel, Taper::Linear, -36.0f, 0.0f, -3.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"duck", "Duck", Unit::Decibel, Taper::Linear, 0.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"duck_threshold", "Duck threshold", Unit::Decibel, Taper::Linear, -60.0f, 0.0f, -30.0f, 20.0f, true, false, false, "%.0f dB", nullptr, 0},
    {"listen", "Listen", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kListens, 2},
};

const MeterDecl kMeters[kMeterCount] = {
    kInputMeter,
    kOutputMeter,
    {"note_hz", "Note", "Hz", MeterKind::Other, 0.0f, kHighestNoteHz},
    {"added", "Added", "dBFS", MeterKind::Other, -60.0f, 0.0f}};

const ParamHint kHints[] = {
    {"note", "Note", Widget::Knob, nullptr},
    {"glide", "Note", Widget::Knob, nullptr},
    {"mode", "Boost", Widget::Choice, nullptr},
    {"boost", "Boost", Widget::Knob, nullptr},
    {"focus", "Boost", Widget::Knob, nullptr},
    {"level", "Boost", Widget::Knob, nullptr},
    {"tail_mode", "Tail", Widget::Choice, nullptr},
    {"tail", "Tail", Widget::Knob, nullptr},
    {"tail_amount", "Tail", Widget::Knob, nullptr},
    {"limit", "Control", Widget::Knob, nullptr},
    {"duck", "Control", Widget::Knob, nullptr},
    {"duck_threshold", "Control", Widget::Knob, nullptr},
    {"listen", "Control", Widget::Choice, nullptr},
};

const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, nullptr, 0};

const Descriptor kDesc = {"org.sonora.root", "AS Root", "EQ", 1, kParams, kParamCount, 1, 2, true};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::root
