// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AutoMatch time from the interface's Preferences (ADR-0233, protocol 72).
//
//   Message  SetAutomatchMs, wire type 13: the type byte, then `ms` as a
//            little-endian u32. Nothing else; a longer or shorter message is
//            refused.
//
// ADR-0027 made the time an engine preference, not a session setting: the
// start-up option `--automatch-ms` sets it, with the same range and default
// as here, and this message changes it while the engine runs. A value out of
// range is refused, by the encoder and by the decoder, with the reason; the
// engine then keeps the time it had, so the operator never ends up with a
// return the Preferences page did not show.
//
// Not on the audio thread: the codec allocates. The engine hands the accepted
// value to the session as SessionConfig::touch_return_ms does at start-up.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::api {

// The protocol that brings the message. messages.h's kProtocolVersion moves
// to it when the message is hooked into wire.h (ADR-0233 §Consequences).
inline constexpr uint32_t kAutomatchProtocolVersion = 72;

inline constexpr uint32_t kAutomatchMinMs = 10;
inline constexpr uint32_t kAutomatchMaxMs = 5000;
// Pro Tools' default, and `--automatch-ms`'s.
inline constexpr uint32_t kAutomatchDefaultMs = 250;

struct SetAutomatchMs {
    uint32_t ms = kAutomatchDefaultMs;
};

inline constexpr bool automatch_ms_in_range(uint32_t ms) {
    return ms >= kAutomatchMinMs && ms <= kAutomatchMaxMs;
}

// Empty when `ms` is in range, else the reason an operator reads.
std::string automatch_range_error(uint32_t ms);

namespace wire {

// After EngineSettingsSet (11) and EngineSettingsReport (12), protocol 71.
inline constexpr uint8_t kSetAutomatchMsType = 13;
inline constexpr std::size_t kSetAutomatchMsBytes = 5;

// Refuses (false, `error`, `out` untouched) a time out of range: no engine
// would take it.
bool encode(const SetAutomatchMs& m, std::string& out, std::string& error);
// Refuses the wrong type byte, a short or long message and a time out of
// range; `out` is then untouched.
bool decode(std::string_view bytes, SetAutomatchMs& out, std::string& error);

}  // namespace wire

}  // namespace sonora::api
