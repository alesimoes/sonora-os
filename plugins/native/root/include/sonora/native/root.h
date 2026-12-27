// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root (ADR-0413, ADR-0011): raises the fundamental of the note a guitar is
// playing. The note is a parameter in Hz, normally played by an automation
// lane the AS Root window writes from an analysis of the take; at 0 nothing is
// added. The boost works on each channel's own signal; the generated tone and
// the tail are mono. Plugin id `root`.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_root();

namespace root {
// Ids are append-only (param.h).
enum : std::uint32_t {
    kBypass = 0,
    kNote,           // Hz; under kLowestNoteHz: no note
    kMode,           // choice, Mode
    kBoost,          // dB, Enhance
    kFocus,          // Q of the band, Enhance
    kLevel,          // dB against the input's level, Generate
    kGlide,          // ms, time constant of the gain; the pitch glides in 12/25 of it
    kTailMode,       // choice, TailMode
    kTail,           // ms, T60 of the tail
    kTailAmount,     // dB, the tail against the boost
    kLimit,          // dBFS the added signal never exceeds
    kDuck,           // dB, the most the key takes off the added signal
    kDuckThreshold,  // dBFS of the key's low end
    kListen,         // choice: off, added only (never in a bounce)
    kParamCount,
};
enum Mode : int { kEnhance = 0, kGenerate };
enum TailMode : int { kWithoutTail = 0, kWithTail };
enum : std::uint32_t { kMeterIn = 0, kMeterOut, kMeterNote, kMeterAdded, kMeterCount };

inline constexpr double kLowestNoteHz = 30.0;
// ui/root_notes writes the lane against this range.
inline constexpr float kHighestNoteHz = 500.0f;
}  // namespace root

}  // namespace sonora::native
