// SPDX-License-Identifier: GPL-3.0-or-later
//
// A head with its loudspeaker on it (ADR-0417 section 9). The one door to a
// head's circuit for whoever plays, measures or exports it: the amplifier, the
// suites and the reference generator. A head's own file leaves its load blank
// but for the tap's ohms, so a spec taken from kHeads directly has no speaker.
//
//   parameters --> cabinets::rig() --> loaded_head() --> HeadEngine --> cab::CabStage
//                                                          (cab_setup(), "cab" on)
//
// The load is there with "cab" off too: the amplifier still drives that
// speaker, and what follows it (AS Cab, a response) is the microphone's side.
#pragma once

#include <cstdint>

#include "cab_model.h"
#include "heads.h"
#include "sonora/cabinets/rig.h"

namespace sonora::native::amp {

// Not real-time. cells is 0, and *error says why, for a voice that is no head,
// a head that is not written, or a speaker whose impedance is not: refused, not
// played into a resistor.
// `table` is kHeads, or kCircuits for the tests that solve the printed circuit.
HeadSpec loaded_head(std::uint32_t voice, const HeadSwitches& s, const cabinets::Rig& r, const char** error,
                     const HeadEntry* table = kHeads);

// "cab_mic" (0 matched, then dynamic, ribbon, ...) as AS Cab's older
// cabinets take it: matched is the dynamic.
constexpr std::uint32_t older_mic(std::uint32_t choice) noexcept { return choice > 0 ? choice - 1 : 0; }

// The same rig for the response.
constexpr cab::CabSetup cab_setup(const cabinets::Rig& r, std::uint32_t position, double distance_cm,
                                  bool mic_on = true) noexcept {
    cab::CabSetup s;
    s.cabinet = r.cabinet;
    s.speaker = r.speaker;
    s.mic = r.mic;
    s.position = position;
    s.distance_cm = distance_cm;
    s.mic_on = mic_on;
    return s;
}

}  // namespace sonora::native::amp
