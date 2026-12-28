// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Vocal Rider (ADR-0416): an automatic fader. It reads how loud the voice
// is (K-weighted mean square, ITU-R BS.1770-5 Annex 1), and moves one gain for
// all channels toward Target, never further than Range down or up. Below Idle
// it stops reading and goes back to unity, so silence and breaths are not
// pushed up. No look-ahead, so no latency. rider_law.h is the law itself.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_vocal_rider();

namespace vocal_rider {
enum : std::uint32_t {
    kBypass = 0,
    kTarget,
    kRangeMin,  // the most the fader goes down, dB <= 0
    kRangeMax,  // the most the fader goes up, dB >= 0
    kAttack,    // 0 slow, 1 fast
    kIdleLevel,
    kOutput,
    kParamCount,
};
// Meter slots (ui_hints.h, telemetry.h).
enum : std::uint32_t { kMeterIn = 0, kMeterOut, kMeterRide, kMeterLevel, kMeterActive, kMeterCount };
}  // namespace vocal_rider

}  // namespace sonora::native
