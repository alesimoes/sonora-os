// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 5, the low end (ADR-0389 section 7), as a processor of its own:
//
//   in -> 10 ms delay -> leveller -> hit bell -> + harmonics -> bass mono
//    \-> what the leveller and the hit detector hear, undelayed
//
// The delay is the time the detector needs: a kick is recognised 5 to 10 ms
// after it starts, so its bell opens as it leaves the delay.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"
#include "sonora/rt.h"

namespace sonora::native::mastering2 {

namespace low_end {
enum : std::uint32_t {
    kBypass = 0,
    kLevel,       // %, how much of the unevenness the leveller takes
    kHit,         // dB on kick and toms
    kHarmonics,   // %
    kMonoFreq,    // these three are AS Bass Mono's own
    kMonoSlope,
    kMonoWidth,
    kParamCount,
};
constexpr std::uint32_t kBands = 8;
constexpr double kLookaheadSeconds = 0.010;
}  // namespace low_end

std::unique_ptr<Processor> make_low_end();

// Beside the parameters, reached by dynamic_cast on what make_low_end()
// returns. Audio thread.
class LowEndSide {
public:
    virtual ~LowEndSide() = default;
    // Where the bands are wanted, dB, kBands values; null: the song's own slope.
    virtual void set_corridor(const float* db) noexcept SONORA_RT = 0;
    // The leveller's gain at each band, dB.
    virtual void level_gains(float* db) const noexcept SONORA_RT = 0;
};

}  // namespace sonora::native::mastering2
