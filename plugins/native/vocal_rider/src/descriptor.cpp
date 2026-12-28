// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Vocal Rider's parameter table, meters and editor hints (ADR-0416).
#include "descriptor.h"

#include "sonora/native/vocal_rider.h"

namespace sonora::native::vocal_rider {

namespace {

const char* const kAttacks[] = {"slow", "fast"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"target", "Target", Unit::Decibel, Taper::Linear, -36.0f, -6.0f, -18.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"range_min", "Range down", Unit::Decibel, Taper::Linear, -12.0f, 0.0f, -6.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"range_max", "Range up", Unit::Decibel, Taper::Linear, 0.0f, 12.0f, 6.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    // Only time constants change, so there is nothing to declick.
    {"attack", "Attack", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f", kAttacks, 2},
    {"idle_level", "Idle level", Unit::Decibel, Taper::Linear, -70.0f, -20.0f, -45.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.vocal_rider", "AS Vocal Rider", "Dynamics", 1, kParams, kParamCount, 1, 2, false};

const MeterDecl kMeters[kMeterCount] = {
    kInputMeter,
    kOutputMeter,
    {"ride", "Fader", "dB", MeterKind::Other, -12.0f, 12.0f},
    {"level", "Voice level", "dB", MeterKind::Other, -60.0f, 0.0f},
    {"active", "Riding", "", MeterKind::Other, 0.0f, 1.0f},
};

const ParamHint kHints[] = {
    {"target", "Ride", Widget::Knob, nullptr},
    {"range_min", "Ride", Widget::Knob, nullptr},
    {"range_max", "Ride", Widget::Knob, nullptr},
    {"attack", "Ride", Widget::Choice, nullptr},
    {"idle_level", "Idle", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, nullptr, 0};

}  // namespace

const Descriptor& rider_descriptor() noexcept { return kDesc; }
const UiHints& rider_ui() noexcept { return kUi; }

}  // namespace sonora::native::vocal_rider
