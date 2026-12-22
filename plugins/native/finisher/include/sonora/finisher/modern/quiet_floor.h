// SPDX-License-Identifier: GPL-3.0-or-later
//
// Modern's quiet floor: the level under which the Finisher's trackers hold
// what they learnt instead of learning from what they hear.
//
// Why: a vocal stem carries the room's bleed between phrases, at -52 to
// -62 dBFS. Classic's floors sit at -60 (the corrector's and the
// compressor's 1e-6 mean power, the level match's -60 LUFS gate), so they
// learnt the bleed: the compressor's programme level settled 40 dB under
// the singer, the corrector shaped for pink spill, and the level match
// steered to the -6 dB the parallel paths' doubling of the bleed asked
// (they add an unreduced copy of anything under their thresholds). The
// next phrase then started 6-8 LU down and recovered at the level match's
// 1 dB a second (test_native_finisher_onset_after_bleed).
//
// -45 is 7 dB over the loudest bleed measured and 3 dB under the quietest
// level the level match is held to (pink at -42 LUFS within 0.5 LU). The
// core's floor is a mean power (unweighted, as its analyser reads it) and
// the level match's a short-term loudness: the same -45 for both.
//
// Classic keeps its own floors to the bit (plan finisher.role_rack 00), and
// so does Modern with no role: the generic profiles render as Classic
// (test_native_finisher_engine).
#pragma once

#include "sonora/finisher/classic/core.h"
#include "sonora/finisher/classic/loudness_match.h"

namespace sonora::finisher::modern {

inline constexpr double kQuietFloorDb = -45.0;
inline constexpr double kQuietFloorPower = 3.1622776601683795e-5;  // 10^(-45/10)

// Once per block, before the core and the level match run: the engine and
// the role can change between blocks. `on`: Modern with a role.
inline void apply_quiet_floor(bool on, FinisherCore& core, LoudnessMatch& level) noexcept SONORA_RT {
    core.set_quiet_floor(on ? kQuietFloorPower : 0.0);
    level.set_gate_lufs(on ? kQuietFloorDb : LoudnessMatch::kGateLufs);
}

}  // namespace sonora::finisher::modern
