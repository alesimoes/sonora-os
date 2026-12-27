// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinets AS Cab computes (ADR-0392): a cabinet, a microphone and its
// place on the cone, as one impulse response. Synthesised from a
// loudspeaker model like the built-in response (cab_builtin.cpp); nothing is
// recorded, measured from a product or shipped as a file.
#pragma once

#include <cstdint>
#include <vector>

namespace sonora::native::cab {

// The "cabinet" choices after Own (0), and those of "mic" and "position".
constexpr std::uint32_t kCabinetCount = 6;
constexpr std::uint32_t kMicCount = 3;
constexpr std::uint32_t kPositionCount = 3;

// Mono, at kBuiltinRate (cab.h), 60 ms. Its power gain averaged over 100 Hz
// to 5 kHz on a logarithmic frequency axis is 0 dB, so a change of cabinet
// or microphone is one of tone. cabinet 1 to kCabinetCount, the others from
// 0; out of range is the first. Not real-time.
std::vector<float> cabinet_response(std::uint32_t cabinet, std::uint32_t mic, std::uint32_t position);

}  // namespace sonora::native::cab
