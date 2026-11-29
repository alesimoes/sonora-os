// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Finisher as a native processor: the SDK wrapper around
// sonora::finisher::FinisherCore (sonora/finisher/core.h). The last insert
// of the master: it keeps the spectrum on a target, opens a muffled mix,
// corrects the Side against the Mid per band and the L/R balance, holds
// peaks that stand over the programme, and ends in a look-ahead ceiling so
// that what it lifts cannot leave the level the limiter before it set.
//
// Two processors share this code and its first eleven parameters:
// make_finisher() here, and make_finisher_track() (plugins/native/
// finisher_track), the per-instrument variant.
//
// Latency (PDC), exact: the core's hop + half the FIR (+ High's look-ahead)
// plus the ceiling's look-ahead. 328 samples Live and 1352 High at 48 kHz;
// the Track variant 256. `quality` reconfigures: it applies at the next
// prepare(), where the latency changes (ADR-0011 1.5).
//
// A/B: `bypass` is the base's latency-compensated crossfade; `match` moves
// the wet level to the dry one's so the louder side does not win.
//
// Target: `profile` picks a profile from the compiled-in data
// (sonora/finisher/profile.h). With `target` = File the spectral target is
// the shape in the "target" file slot instead (the same JSON Tonal Trim
// reads: the Master Assistant and a reference write it), and the rest of
// the profile stays. A change glides over 250 ms.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_finisher();

namespace finisher_params {
enum : std::uint32_t {
    kBypass = 0,
    kDepth,     // percent: how much of the spectral correction is applied
    kRange,     // dB: the ceiling of a band's spectral correction (<= 6 dB)
    kSpeed,     // x: divides the per-band attack and release times
    kLow,       // Hz: bands centred below stay at 0 dB
    kHigh,      // Hz: bands centred above stay at 0 dB
    kOpen,      // percent: the air shelf when the source is muffled
    kDynamics,  // percent: scales the profile's compression ratio
    kMatch,     // toggle: level-matched A/B
    kTarget,    // choice: Profile, File (the "target" file slot)
    kProfile,   // choice: the profile, from the variant's data file
    kCommonCount,
    // Master only, appended.
    kWidth = kCommonCount,  // percent: per-band Side-over-Mid correction
    kAmbience,              // percent: lifts the Side above 300 Hz
    kBalance,               // percent: L/R balance correction
    kGuard,                 // toggle: the output ceiling
    kCeiling,               // dB: the ceiling's level
    kQuality,               // choice: Live, High (reconfigures)
    kMasterCount,
};
}  // namespace finisher_params

}  // namespace sonora::native
