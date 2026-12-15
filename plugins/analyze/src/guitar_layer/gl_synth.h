// SPDX-License-Identifier: GPL-3.0-or-later
//
// The clean layer's notes as audio (ADR-0381 §1.4): every voice of every
// sounding note is one common/pluck string, started at the note's start,
// damped at its end (a hand on the string) and cut 100 ms later with a 5 ms
// fade, so a muted note's span holds nothing but that tail of the note
// before it. Muted notes are not played. Deterministic: a voice's burst is
// seeded by its start frame and semitone, so editing one note leaves every
// other note's sound as it was. Offline; allocates.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/api/guitar_layer.h"

namespace sonora::analyze::guitar_layer {

inline constexpr double kReleaseT60S = 0.06;
inline constexpr double kTailS = 0.1;
inline constexpr double kPalmDecayDivisor = 5.0;

// The open-string decay for `hz` at the decay setting (0 short .. 1 long).
double open_t60(double hz, double decay);

// `length` frames at a.sample_rate, mono.
std::vector<float> synthesize_layer(const api::LayerAnalysis& a);

std::uint64_t voice_seed(std::int64_t start, int semitone);

}  // namespace sonora::analyze::guitar_layer
