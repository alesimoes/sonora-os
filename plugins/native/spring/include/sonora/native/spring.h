// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Spring (ADR-0412): a spring reverb, a studio pair of springs or a
// guitar amplifier's tank. Each spring is a feedback delay line with a chain
// of stretched all-passes that gives the chirp of a helical spring. No
// latency. Plugin id `spring`.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_spring();

namespace spring {
// Ids are append-only (param.h).
enum : std::uint32_t {
    kBypass = 0,
    kTank,      // choice, Tank
    kDecay,     // s, reverberation time at 1 kHz
    kPredelay,  // ms
    kLowCut,    // Hz, what reaches the springs
    kBass,      // dB, on the return
    kTreble,    // dB, on the return
    kWidth,     // %, studio tank only
    kMix,       // %
    kLimiter,   // toggle: the limiter ahead of the springs
    kParamCount,
};
enum Tank : int { kStudio = 0, kAmp };
// Telemetry meter slots.
enum : std::uint32_t { kMeterGr = 0, kMeterIn, kMeterOut, kMeterCount };
constexpr double kMaxPredelaySeconds = 0.2;
constexpr double kLimiterThresholdDb = -12.0;
}  // namespace spring

}  // namespace sonora::native
