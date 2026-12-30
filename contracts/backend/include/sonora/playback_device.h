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

// As BackendConfig::playback_device: whatever the server plays through by
// default, even beside a USB interface. No device has this name: a server's
// are never a bare word after '@'.
inline constexpr const char* kFollowSystemOutput = "@system";

// `device` without the server id pipewire-jack appends to a client name that
// is taken ("WH-1000XM5-320"); unchanged when it ends in none.
inline std::string without_server_id(const std::string& device) {
    const std::size_t dash = device.find_last_not_of("0123456789");
    const bool id = dash != std::string::npos && dash > 0 && dash + 1 < device.size() &&
                    device[dash] == '-';
    return id ? device.substr(0, dash) : device;
}

// What `chosen` is called now: itself while present, and after a reconnect
// renumbered it, the one device that differs only in the id. Empty when
// absent, or when two could be it.
inline std::string present_name(const std::vector<PortInfo>& all, const std::string& chosen) {
    for (const PortInfo& p : all) {
        if (p.device == chosen) return chosen;
    }
    const std::string base = without_server_id(chosen);
    if (base == chosen) return {};
    std::string found;
    for (const PortInfo& p : all) {
        if (p.device == found || without_server_id(p.device) != base) continue;
        if (!found.empty()) return {};
        found = p.device;
    }
    return found;
}

// Whether the server said which device it plays through by default.
inline bool has_system_default(const std::vector<PortInfo>& all) {
    for (const PortInfo& p : all) {
        if (p.system_default) return true;
    }
    return false;
}

// The ports of `all` (physical playback ports, grouped by device, in channel
// order) that the outputs connect to, out_1 to the first. In order:
//  - `preferred`, the operator's choice, when present (present_name());
//  - the playback half of the USB card `capture_device` names, so a session
//    recording from the interface also plays through it (not with
//    kFollowSystemOutput);
//  - the server's default output, so a laptop with no interface plays where
//    every other program does;
//  - the playback half of the card `capture_device` names, USB or not;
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
    const bool follow = preferred == kFollowSystemOutput;
    const std::string present = follow ? std::string() : present_name(all, preferred);
    if (!present.empty() && take(present, false)) return chosen;
    if (!follow && !capture_device.empty()) {
        const std::string card = card_of(capture_device);
        for (const PortInfo& p : all) {
            if (p.usb && card_of(p.device) == card && take(capture_device, true)) return chosen;
        }
    }
    for (const PortInfo& p : all) {
        if (p.system_default && take(p.device, false)) return chosen;
    }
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
