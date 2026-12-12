// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS De-Hum: a mains hum and buzz remover (ADR-0370). Removes a fundamental
// at 50 or 60 Hz and every harmonic of it up to 8 kHz from a recorded or live
// track, without carving the notes that sit near a harmonic.
//
// Track (the default) estimates the hum, harmonic by harmonic, from the
// signal itself and subtracts a synthesised copy: nothing is a filter, so
// nothing rings and a played note 3 Hz from a harmonic is untouched, and the
// audio path has no latency. The price is a lock time of about 1 s and the
// averaging time (Adapt) before the hum is fully gone. Notch is a bank of
// narrow resonators on the same mains tracker: immediate, but a notch.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_dehum();

namespace dehum {
// Parameter indices (ids are stable, the table only grows at the end).
enum : std::uint32_t {
    kBypass = 0,
    kMains,
    kTop,
    kDepth,
    kWidth,
    kAdapt,
    kTaper,
    kMode,
    kHold,
    kLearn,
    kListen,
    kParamCount,
};
// Meter and curve slots published to the editor (UiHints order).
enum : std::uint32_t { kMeterIn = 0, kMeterOut, kMeterF0, kMeterHarmonics, kMeterStatus, kMeterCount };
enum : std::uint32_t { kCurveRemoved = 0, kCurveCount };
inline constexpr std::uint32_t kCombPoints = 128;
inline constexpr float kCombMaxHz = 8000.0f;
inline constexpr float kCombFloorDb = -100.0f;
// kMeterStatus: what the lamp shows.
enum : int { kStatusSearching = 0, kStatusLocking = 1, kStatusLocked = 2 };
}  // namespace dehum

}  // namespace sonora::native
