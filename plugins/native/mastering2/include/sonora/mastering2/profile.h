// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a Master run learned about one song and why it set each stage as it
// did (ADR-0389 section 4). It travels in the processor's state as text
// (sonora/native/state_data.h), schema 1. The parameters are not repeated
// here: this is only what no parameter holds.
//
// Reasons are codes with their figures, never sentences: the interface owns
// the words. Control threads only.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::native::mastering2 {

constexpr int kProfileSchema = 1;
constexpr std::uint32_t kCorridorBands = 8;

struct Reason {
    std::uint32_t stage = 0;       // from 0, StageId
    std::string code;              // "low_end_uneven", "nothing_to_do"
    std::vector<double> figures;   // what was measured, in the code's order
};

struct Resonance {
    double hz = 0.0;
    double excess_db = 0.0;  // over its octave's mean
};

struct Profile {
    bool measured = false;  // false: nothing learned, the rest is meaningless
    double integrated_lufs = -200.0;
    double true_peak_dbtp = -200.0;
    // Level of each leveller band over the bands' mean, dB: where the low end
    // is wanted. Empty corridor: the leveller uses the song's own slope.
    bool has_corridor = false;
    std::array<double, kCorridorBands> corridor_db{};
    double kick_hz = 0.0;  // 0: none found
    double tom_hz = 0.0;
    std::vector<Resonance> resonances;
    std::vector<Reason> reasons;
};

// Empty text for a profile that is not measured.
std::string write_profile(const Profile& p);
// On failure `out` is unchanged and `error` says why. Empty text: not measured.
bool read_profile(const std::string& text, Profile& out, std::string& error);

}  // namespace sonora::native::mastering2
