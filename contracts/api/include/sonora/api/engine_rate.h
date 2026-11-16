// SPDX-License-Identifier: GPL-3.0-or-later
//
// Switching the engine to a session's sample rate (ADR-0270, protocol 92).
// Pro Tools moves the audio interface to the rate of the session it opens;
// so does Sonora. The engine's buffers, plug-ins and backend are sized for
// one rate (ADR-0003), so a switch is a restart of the engine at the new
// rate, never a change under a running Session::process().
//
//   Command  "engine.rate.switch"  no target; argument: the rate in Hz, in
//                                  decimal, one of kSwitchableRates
//   Capability "engine.rate" in Hello::capabilities.
//
// Ok means the engine has moved the audio server to the rate (or has none
// to move) and leaves at once to start again at it: every client sees the
// link drop, reconnects, and reads the new rate in Hello and in the
// document. The session the operator asked for is the client's to Load
// then; the engine that comes back opens an empty one. A rate already
// running is Ok and nothing restarts.
//
// Refused, and nothing changes: a take is recording, a rate not in the
// list, or an audio server that would not move to it (its allowed rates
// do not hold it; audio-stack/README.md says how to allow them).
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::api {

inline constexpr const char* kCapabilityEngineRate = "engine.rate";
inline constexpr const char* kCommandSwitchRate = "engine.rate.switch";

// The rates a session may run at; New Session lists the same.
inline constexpr uint32_t kSwitchableRates[] = {44100, 48000, 88200, 96000};

inline bool is_switchable_rate(uint32_t rate) {
    for (const uint32_t r : kSwitchableRates) {
        if (r == rate) return true;
    }
    return false;
}

inline std::string switch_rate_argument(uint32_t rate) { return std::to_string(rate); }

// The argument back as a rate, or false with words naming what is wrong.
inline bool parse_switch_rate(const std::string& argument, uint32_t& rate, std::string& why) {
    rate = 0;
    if (argument.empty() || argument.size() > 6) {
        why = "engine.rate.switch takes a sample rate in Hz, not \"" + argument + "\"";
        return false;
    }
    uint32_t value = 0;
    for (const char c : argument) {
        if (c < '0' || c > '9') {
            why = "engine.rate.switch takes a sample rate in Hz, not \"" + argument + "\"";
            return false;
        }
        value = value * 10 + static_cast<uint32_t>(c - '0');
    }
    if (!is_switchable_rate(value)) {
        why = std::to_string(value) + " Hz is not a session rate (44100, 48000, 88200 or 96000)";
        return false;
    }
    rate = value;
    return true;
}

}  // namespace sonora::api
