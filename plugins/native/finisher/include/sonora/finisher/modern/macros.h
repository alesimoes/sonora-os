// SPDX-License-Identifier: GPL-3.0-or-later
//
// The four Modern macros (plan finisher.role_rack A.8): Body, Bite, Smash,
// Space, each 0-200 %, scaling the paths that answer to it. 100 % is the
// path as the profile has it ("as mixed"); 0 % silences it, which is how
// "every path amount at 0" leaves exactly the Modern base; 200 % is
// +6 dB. A linear amount, not dB, so 0 is a true zero and the sleeping
// path costs nothing (path_runner.h).
//
//   Body  - the low paths: bass sub, guitar sub, guitar body;
//   Bite  - the mid edge: guitar punch, bass grit, snare punch, presence;
//   Smash - the crushed parallel compression: voice smash, drum smash;
//   Space - the internal short spaces: snare verb.
#pragma once

#include <array>

#include "sonora/finisher/modern/paths.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr float kMacroMaxPercent = 200.0f;

// Percent per macro, in Macro order minus None (Body, Bite, Smash, Space).
using MacroValues = std::array<float, kMacroCount>;

// The linear gain of a path into the sum: its level times its macro.
// Non-finite or negative amounts read as 0 (silence), never as a jump.
float path_gain(const PathSpec& path, const MacroValues& macros) noexcept;

// The same from the two numbers the audio thread keeps per path.
float path_gain(float level_linear, Macro macro, const MacroValues& macros) noexcept SONORA_RT;

}  // namespace sonora::finisher::modern
