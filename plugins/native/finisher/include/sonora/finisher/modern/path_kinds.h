// SPDX-License-Identifier: GPL-3.0-or-later
//
// The catalogue of Modern path kinds (plan finisher.role_rack 0b, C2): each
// kind is one of the hand mix's parallel buses, rebuilt from the same
// native kernels with the values it was mixed with
// (brain/research/2026-12-20-uofend-mix-architecture.md, as saved
// 2026-12-20 16:41). A role profile (S2) names the kinds it uses and may
// override the level, the macro or any stage value through the schema-2
// data; the catalogue holds only the generic part.
//
// Generic vs recording (plan 0b, C2): narrow moves of a bus EQ that belong
// to the source recording (Q >= 4 with |gain| >= 4 dB; the guitar sub's
// 364 Hz Q18 +9.3, 589 Hz Q7.4 +10.6 and 527 Hz -19 dB) are not in a kind:
// they go to the profile's taste layer (C3), where Learn re-measures them
// on another song.
//
// Control threads only: builds strings.
#pragma once

#include <cstddef>
#include <string_view>

#include "sonora/finisher/modern/paths.h"

namespace sonora::finisher::modern {

enum class PathKind : std::uint8_t {
    // Essential (measured loudness or tone effect, plan 0b).
    VoiceSmash,
    BassSub,
    GuitarSub,
    GuitarPunch,
    BassGrit,
    // Medium.
    SnarePunch,
    DrumSmash,
    GuitarPresence,
    // Cosmetic.
    SnareVerb,
    GuitarBody,
};
inline constexpr std::size_t kPathKindCount = 10;

// How the level is set (plan 0b): `AsMixed` reproduces the hand mix (the
// acceptance session); `Fresh` is a new instance on another song, where a
// cosmetic path starts 6 dB under its hand value and Space raises it.
enum class PathUse : std::uint8_t { AsMixed, Fresh };
inline constexpr double kCosmeticFreshDb = -6.0;

std::string_view path_kind_id(PathKind kind) noexcept;
bool find_path_kind(std::string_view id, PathKind& out) noexcept;

// The kind as a runnable spec. `eco` replaces each Neural Tube stage with
// the Saturator (plan A.6: the eco variant of a heavy profile).
PathSpec make_path(PathKind kind, PathUse use = PathUse::AsMixed, bool eco = false);

}  // namespace sonora::finisher::modern
