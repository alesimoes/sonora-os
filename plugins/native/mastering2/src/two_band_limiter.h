// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 13, the limiter (ADR-0389 section 8), as a processor of its own:
//
//   drive -> split at 120 Hz -> the lows give way on a peak, up to "low first"
//         -> sum -> LookaheadLimiter -> TruePeakGuard
//
// A kick that is over the ceiling is turned down in its own band first, so the
// voice over it is not. The last two blocks are AS Limiter's and hold the
// ceiling whatever the first one did.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native::mastering2 {

namespace two_band {
enum : std::uint32_t {
    kBypass = 0,
    kDrive,
    kCeiling,   // dBTP
    kRelease,   // ms, for a single peak; up to four times it under sustained reduction
    kLowFirst,  // dB, the most the lows give way before the whole does
    kParamCount,
};
constexpr double kSplitHz = 120.0;
}  // namespace two_band

std::unique_ptr<Processor> make_two_band_limiter();

}  // namespace sonora::native::mastering2
