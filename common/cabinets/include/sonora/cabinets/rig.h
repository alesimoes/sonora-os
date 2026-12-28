// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet a head of AS Amp plays through (ADR-0417 section 9): its own
// choices, where 0 is always "matched", turned into the catalogue's numbers.
// The processor, its curve and the tests resolve them here; the panel does the
// same from the catalogue's map, and a test holds the two together.
//
// Matched follows the head: a rig nobody touched is the head's partner
// (kPartners), and becomes the new head's when another is picked.
#pragma once

#include <cstdint>

#include "sonora/cabinets/catalog.h"

namespace sonora::cabinets {

// "cab_shape" has this many choices after Matched. A cabinet appended to the
// catalogue must be a shape, or this count and rig() no longer hold.
inline constexpr std::uint32_t kShapeCount = kCabinetCount - kFirstShape + 1;

// AS Amp's "cab_shape", "cab_speaker" and "cab_mic", as stored.
struct RigChoices {
    std::uint32_t shape = 0;    // 1 is kFirstShape; the older six voicings have no speaker to load an amplifier with
    std::uint32_t speaker = 0;  // 1 is kSpeakers[0]
    std::uint32_t mic = 0;      // 1 is kMics[0]
};

// In the catalogue's numbers, nothing left to resolve.
struct Rig {
    std::uint32_t cabinet = kFirstShape;  // CabinetInfo::choice
    std::uint32_t speaker = 1;            // kSpeakers[speaker - 1]; never 0
    std::uint32_t mic = 0;                // kMics[mic]
};

// Null for a "voice" that is not a head.
constexpr const Partner* partner(std::uint32_t voice) noexcept {
    for (const Partner& p : kPartners)
        if (p.voice == voice) return &p;
    return nullptr;
}

// A choice past its last is Matched; a voice without a partner has the first.
constexpr Rig rig(std::uint32_t voice, const RigChoices& c) noexcept {
    const Partner* found = partner(voice);
    const Partner& p = found != nullptr ? *found : kPartners[0];
    const bool own_shape = c.shape >= 1 && c.shape <= kShapeCount;
    Rig r;
    r.cabinet = own_shape ? kFirstShape + c.shape - 1 : p.cabinet;
    // Another shape brings the speaker it usually has, not the partner's.
    r.speaker = c.speaker >= 1 && c.speaker <= kSpeakerCount ? c.speaker
                : own_shape                                  ? kCabinets[r.cabinet - 1].matched
                                                             : p.speaker;
    r.mic = c.mic >= 1 && c.mic <= kMicCount ? c.mic - 1 : p.mic;
    return r;
}

}  // namespace sonora::cabinets
