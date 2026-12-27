// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Rotary (ADR-0414): a two-rotor rotating speaker. The input is folded to
// mono (one cabinet), split at 800 Hz by a fourth-order Linkwitz-Riley
// crossover, and each band is played by its own rotor (rotor.h): a horn above
// and a drum below, turning against each other, each with its own motor that
// accelerates and brakes. Three virtual microphones hear them, at 0 and at
// plus and minus 90 degrees:
//
//   L = m + w s,  R = m - w s,   s = (mic(+90) - mic(-90)) / 2
//
// so the mono fold of the wet signal is the front microphone alone at every
// Width: nothing cancels when the mix is summed. A mono instance is that
// microphone. The dry path is each channel's own input, bit-exact at Mix 0;
// no latency is reported (the Doppler delay is the effect, not look-ahead).
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_rotary();

namespace rotary {
enum : std::uint32_t {
    kBypass = 0,
    kSpeed,
    kRamp,
    kBalance,
    kDistance,
    kWidth,
    kMix,
    kOutput,
    kParamCount,
};
enum : int { kSlow = 0, kFast, kBrake };
// Telemetry meters: the rotors' actual speeds.
enum : std::uint32_t { kMeterHornRpm = 0, kMeterDrumRpm };
constexpr double kCrossoverHz = 800.0;
}  // namespace rotary

}  // namespace sonora::native
