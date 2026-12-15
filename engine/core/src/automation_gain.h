// SPDX-License-Identifier: GPL-3.0-or-later
//
// What automation_apply.cpp and automation_fader.cpp share on the audio
// thread.
#pragma once

#include "sonora/playback_plan.h"

namespace sonora {

// A volume lane's level as a gain: the floor is silence, not -144 dB of
// signal (ADR-0373 §6).
inline float lane_gain(float db) noexcept SONORA_RT {
    return db > kAutoMinGainDb ? auto_gain_of_db(db) : 0.0f;
}

}  // namespace sonora
