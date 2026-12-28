// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger's parameter table, meters and editor hints (ADR-0400
// section 8).
#include "descriptor.h"

#include "sonora/drumkit/kit.h"

namespace sonora::native::drumtrigger {

namespace {

// By drumkit::Drum, append-only.
const char* const kDrums[] = {"kick", "snare", "high tom", "mid tom", "floor tom"};
static_assert(sizeof kDrums / sizeof kDrums[0] == drumkit::kDrumCount, "one choice per drum of a kit");
constexpr float kLastDrum = static_cast<float>(drumkit::kDrumCount - 1);
const char* const kKeyModes[] = {"off", "veto", "trigger"};
const char* const kPolarities[] = {"+", "-"};
const char* const kTimings[] = {"live", "aligned"};
const char* const kListens[] = {"off", "sample", "rejected", "key"};

constexpr float kOffsetMs = static_cast<float>(kMaxOffsetMs);

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    // The drum, the offset, the polarity and the length are read when a hit
    // starts: a sounding sample is not touched, so nothing steps.
    {"drum", "Drum", Unit::Choice, Taper::Stepped, 0.0f, kLastDrum, 0.0f, 0.0f, false, false, false, "%.0f", kDrums, drumkit::kDrumCount},
    {"threshold", "Threshold", Unit::Decibel, Taper::Linear, -60.0f, 0.0f, -24.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"reject", "Reject", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"retrigger", "Retrigger", Unit::Milliseconds, Taper::Log, 10.0f, 200.0f, 35.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"key_mode", "Key", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, false, false, "%.0f", kKeyModes, 3},
    {"dynamics", "Dynamics", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 60.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"ref_level", "Reference level", Unit::Decibel, Taper::Linear, -40.0f, 0.0f, -10.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"offset", "Offset", Unit::Milliseconds, Taper::Linear, -kOffsetMs, kOffsetMs, 0.0f, 20.0f, true, false, false, "%.2f ms", nullptr, 0},
    {"polarity", "Polarity", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kPolarities, 2},
    // Resampled off the audio thread, so it waits for the next prepare().
    {"tune", "Tune", Unit::None, Taper::Linear, -12.0f, 12.0f, 0.0f, 0.0f, false, true, false, "%.1f st", nullptr, 0},
    {"length", "Length", Unit::Milliseconds, Taper::Log, 20.0f, 1000.0f, 1000.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"level", "Level", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    // Aligned by default, against ADR-0011 Amendment 3 (ADR-0400 section 4):
    // the owner asks for the sample exactly on the hit, which no plugin can
    // do without hearing the hit first.
    {"timing", "Timing", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kTimings, 2},
    // An audition. While the host renders offline it is Off (Transport).
    {"listen", "Listen", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 0.0f, 0.0f, false, false, true, "%.0f", kListens, 4},
};

const Descriptor kDesc = {"org.sonora.drumtrigger", "AS Drum Trigger", "Dynamics", 1, kParams, kParamCount, 1, 2, true};

const MeterDecl kMeters[kMeterCount] = {
    kInputMeter,
    {"key", "Key", "dB", MeterKind::Other, -60.0f, 6.0f},
    {"hit_level", "Hit level", "dB", MeterKind::Other, -60.0f, 6.0f},
    {"hit_kind", "Hit", "", MeterKind::Other, 0.0f, 4.0f},
    {"hit_count", "Hits", "", MeterKind::Other, 0.0f, static_cast<float>(kHitCountWrap)},
    {"suggest_offset", "Suggested offset", "ms", MeterKind::Other, -kOffsetMs, kOffsetMs},
    {"suggest_polarity", "Suggested polarity", "", MeterKind::Other, 0.0f, 1.0f},
    kOutputMeter,
};

const ParamHint kHints[] = {
    {"drum", "Kit", Widget::Choice, nullptr},
    {"threshold", "Detect", Widget::Knob, nullptr},
    {"reject", "Detect", Widget::Knob, nullptr},
    {"retrigger", "Detect", Widget::Knob, nullptr},
    {"key_mode", "Key", Widget::Choice, nullptr},
    {"dynamics", "Sample", Widget::Knob, nullptr},
    {"ref_level", "Sample", Widget::Knob, nullptr},
    {"tune", "Sample", Widget::Knob, nullptr},
    {"length", "Sample", Widget::Knob, nullptr},
    {"level", "Sample", Widget::Knob, nullptr},
    {"offset", "Timing", Widget::Knob, nullptr},
    {"polarity", "Timing", Widget::Switch, nullptr},
    {"timing", "Timing", Widget::Switch, nullptr},
    {"listen", "Output", Widget::Choice, nullptr},
    {"mix", "Output", Widget::Fader, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, nullptr, 0};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui() noexcept { return kUi; }

}  // namespace sonora::native::drumtrigger
