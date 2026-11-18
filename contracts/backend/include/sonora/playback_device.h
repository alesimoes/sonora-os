// SPDX-License-Identifier: GPL-3.0-or-later
//
// Contract file (ADR-0007 §4.2, §6). Owners: rt-engineer and driver-engineer
// jointly. Which device's playback ports the session's outputs feed.
#pragma once

#include <string>
#include <vector>

#include "sonora/audio_backend.h"

namespace sonora::backend {

// The card a PipeWire device name belongs to. PipeWire names the two halves
// of one card differently ("alsa_input.usb-X-00.multichannel-input" and
// "alsa_output.usb-X-00.multichannel-output"), so the capture device's name
// never equals its playback device's. Any other name (jackd's "system") is
// its own card.
inline std::string card_of(const std::string& device) {
    for (const char* prefix : {"alsa_input.", "alsa_output."}) {
        const std::string p = prefix;
        if (device.compare(0, p.size(), p) != 0) continue;
        const std::string rest = device.substr(p.size());
        const std::size_t profile = rest.rfind('.');
        return profile == std::string::npos ? rest : rest.substr(0, profile);
    }
    return device;
}

// The ports of `all` (physical playback ports, grouped by device, in channel
// order) that the outputs connect to, out_1 to the first. In order:
//  - `preferred`, the operator's choice, when present;
//  - the playback half of the card `capture_device` names, so a session
//    recording from the interface also plays through it;
//  - select_device()'s default once the wait is over: the one USB device,
//    else the one other device;
//  - the first device listed, rather than outputs that play to nothing.
// Empty only when `all` is.
inline std::vector<PortInfo> select_playback(const std::vector<PortInfo>& all,
                                             const std::string& preferred,
                                             const std::string& capture_device) {
    std::vector<PortInfo> chosen;
    const auto take = [&](const std::string& device, bool by_card) {
        const std::string card = card_of(device);
        for (const PortInfo& p : all) {
            if (by_card ? card_of(p.device) == card : p.device == device) {
                chosen.push_back(p);
            }
        }
        return !chosen.empty();
    };
    if (!preferred.empty() && take(preferred, false)) return chosen;
    if (!capture_device.empty() && take(capture_device, true)) return chosen;
    std::string ambiguous;
    if (select_device(all, "", chosen, ambiguous, true) && !chosen.empty()) {
        return chosen;
    }
    chosen.clear();
    if (!all.empty()) take(all.front().device, false);
    return chosen;
}

}  // namespace sonora::backend
