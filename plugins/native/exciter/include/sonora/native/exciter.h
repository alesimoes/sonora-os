// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Exciter (ADR-0411, ADR-0011): a parallel harmonic enhancer. Two side
// paths are cut out of the input, driven into a soft asymmetric curve and
// added back to the untouched signal: the high side from Tune up (600 Hz to
// 5 kHz), the low side from Tune down (50 to 200 Hz). With both Mix controls
// at 0 the output is the input. Plugin id `exciter`.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_exciter();

namespace exciter {
// Ids are append-only (param.h).
enum : std::uint32_t {
    kBypass = 0,
    kHighTune,   // Hz
    kHighDrive,  // %
    kHighMix,    // %
    kLowTune,    // Hz
    kLowDrive,   // %
    kLowMix,     // %
    kOutput,     // dB
    kListen,     // choice: off, added only (never in a bounce)
    kQuality,    // choice, Quality; reconfigures
    kParamCount,
};
enum Quality : int { kEco = 0, kStandard, kHigh, kOff };
enum : std::uint32_t { kMeterIn = 0, kMeterOut, kMeterAdded, kMeterCount };
}  // namespace exciter

}  // namespace sonora::native
