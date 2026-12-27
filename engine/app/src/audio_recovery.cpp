// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/audio_recovery.h"

#include "sonora/switchable_backend.h"

namespace sonora {

bool AudioRecovery::let_go(std::string& capture_device) {
    const std::string device = audio_.capture_device();
    const uint32_t period = audio_.buffer_frames();
    if (!audio_.let_go()) return false;
    if (!device.empty()) capture_device = device;
    // Lost again before it was found: the period that counts is still the
    // one the plug-ins were started with.
    if (period_ == 0) period_ = period;
    lost_ = true;
    return true;
}

std::string AudioRecovery::found(bool& stay) {
    stay = false;
    if (!lost_ || !audio_.has_backend() || audio_.fatal()) return {};
    // 0 until the first period (audio_backend.h): asked again at the next
    // attempt, or the operator is told the buffer changed to 0 frames.
    const uint32_t now = audio_.buffer_frames();
    if (now == 0) return {};
    lost_ = false;
    const std::string device = audio_.capture_device();
    std::string text = "The audio is back" + (device.empty() ? std::string() : " on " + device);
    if (period_ != 0 && now != period_) {
        stay = true;
        text += " with a buffer of " + std::to_string(now) + " frames, not " +
                std::to_string(period_) +
                "; save and restart Sonora so the plug-ins run at the new buffer";
    }
    return text;
}

}  // namespace sonora
