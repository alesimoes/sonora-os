// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim's roles (plan native-finishers-v2, section 1.1): what kind of
// track the plugin is on, as data. A role picks the band that is matched and
// how finely, nothing else: the FIR's length, and so the declared latency, is
// the same for every role. None is the grid there was before roles, so a state
// saved without one keeps its sound.
//
// Every role's grid has a different number of points (a test holds that): the
// saved measurement is known to be for its own grid by its size, so a change
// of role reads "learn again", never another role's curve.
#pragma once

#include <cstdint>

#include "sonora/tonaltrim/match_geometry.h"

namespace sonora::tonaltrim {

// In the order of the `role` parameter's choices; append only.
enum class MatchRole : std::uint32_t { None = 0, Guitar, Bass, Kick, Snare, Toms, Overheads, Vocal, Keys, Mix, Count };

// The smoothing says how narrow a difference may be before it is the notes or
// the hit and not the timbre: broad under the corner, finer above. The mix uses
// 96 points per octave here; the 5103-point one (kMixMatchGrid) is `match_band` Mix.
inline MatchGridSpec match_role_spec(MatchRole role) noexcept {
    constexpr double k24 = 1.0 / 24.0, k12 = 1.0 / 12.0, k6 = 1.0 / 6.0, k3 = 1.0 / 3.0;
    switch (role) {
        case MatchRole::Bass: return {30.0, 5000.0, 96, 250.0, k3, k24, 0.0};
        // No boost under 35 Hz: there is no kick there, only room and rumble.
        case MatchRole::Kick: return {30.0, 12000.0, 96, 200.0, k6, k24, 35.0};
        case MatchRole::Snare: return {80.0, 14000.0, 96, 300.0, k6, k24, 0.0};
        case MatchRole::Toms: return {60.0, 15000.0, 96, 0.0, k12, k12, 0.0};
        case MatchRole::Overheads: return {60.0, 16000.0, 96, 0.0, k12, k12, 0.0};
        // Narrower would copy the other singer's formants.
        case MatchRole::Vocal: return {100.0, 12000.0, 96, 0.0, k6, k6, 0.0};
        case MatchRole::Keys: return {40.0, 14000.0, 96, 0.0, k12, k12, 0.0};
        case MatchRole::Mix: return {20.0, 20000.0, 96, 0.0, k24, k24, 0.0};
        case MatchRole::None:
        case MatchRole::Guitar:
        case MatchRole::Count: break;
    }
    return kGuitarMatchGrid;
}

// The spec with its top edge under what the sample rate can carry.
inline MatchGridSpec fitted_to_rate(MatchGridSpec spec, double rate) noexcept {
    if (rate > 0.0 && spec.high_hz >= 0.49 * rate) spec.high_hz = 0.45 * rate;
    return spec;
}

}  // namespace sonora::tonaltrim
