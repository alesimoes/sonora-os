// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Resonance (ADR-0397, ADR-0011 N5): a dynamic resonance and harshness
// suppressor. About 150 narrow bands are each compared with the half octave
// around them, some 94 times a second; a band that stands out is lowered for
// as long as it stands out, and nothing else is touched. The comparison is a
// ratio, so it does the same work on a quiet passage as on a loud one.
// Linear phase; the latency is exact and reported (2560 samples at 44.1 and
// 48 kHz). Plugin id `resonance`. It replaces AS Vocal Balance in the lists;
// that processor stays for the sessions and the Vocal Glue that use it.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_resonance();

namespace resonance {
// Ids are append-only (param.h).
enum : std::uint32_t {
    kBypass = 0,
    kDepth,      // %, how much of the excess is taken
    kSharpness,  // %, 0 wide cuts, 100 as narrow as the analysis resolves
    kDetect,     // dB a band must stand over its surroundings
    kMaxCut,     // dB, no band is ever cut more
    kAttack,     // ms
    kRelease,    // ms
    kLow,        // Hz, nothing is cut below
    kHigh,       // Hz, nothing is cut above
    kMode,       // choice, Mode
    kMix,        // %
    kOutput,     // dB
    kListen,     // choice: off, delta
    kParamCount,
};
enum Mode : int { kLinked = 0, kMidSide, kMidOnly, kSideOnly };
// Telemetry: meter slots and curves.
enum : std::uint32_t { kMeterGr = 0, kMeterIn, kMeterOut, kMeterCount };
// The gain in dB (0 down to -24) over log frequency, 20 Hz to 20 kHz: of both
// channels (or the mid), and of the side. The side's has no points in the
// linked mode and on a mono track.
enum : std::uint32_t { kCurveReduction = 0, kCurveSide, kCurveCount };
constexpr std::uint32_t kCurvePoints = 128;
}  // namespace resonance

}  // namespace sonora::native
