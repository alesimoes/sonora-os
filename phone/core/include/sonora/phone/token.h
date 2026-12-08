// SPDX-License-Identifier: GPL-3.0-or-later
//
// The page's secret (ADR-0361 section 5): 16 random bytes as 32 lower-case
// hex characters, the first path segment of every URL. Made by the helper
// each time it starts, so switching the window off revokes it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace sonora::phone {

constexpr std::size_t kTokenBytes = 16;

// Fills `out` with `size` bytes from the system's random source; false if
// it could not (the helper then refuses to start rather than use weak bytes).
using RandomSource = std::function<bool(uint8_t* out, std::size_t size)>;

// Empty when `random` fails.
std::string make_token(const RandomSource& random);

// Constant-time in the length of `expected`: how much of a guess matched is
// never visible in the time the answer takes.
bool tokens_equal(const std::string& expected, const std::string& given);

}  // namespace sonora::phone
