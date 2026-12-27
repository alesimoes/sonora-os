// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Filter (ADR-0415): a four-stage low-pass ladder with resonance to
// self-oscillation, an envelope follower on the cutoff and a 2 or 4 pole
// output tap. src/ladder_core.h has the circuit equations.
#pragma once

#include <complex>
#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_filter();
// The small-signal curve the editor draws (response.h, ADR-0272): the ladder
// at the set cutoff, the envelope at rest.
const ResponseModel* filter_response() noexcept;

namespace ladder {

enum : std::uint32_t {
    kBypass = 0,
    kCutoff,
    kResonance,
    kPoles,
    kEnvAmount,
    kEnvSens,
    kResponseSpeed,
    kDrive,
    kMix,
    kOutput,
    kQuality,
    kParamCount,
};

inline constexpr double kMinCutoffHz = 20.0;
inline constexpr double kMaxCutoffHz = 20000.0;
// The resonance at which the small-signal loop gain reaches one, percent.
inline constexpr double kOscillationPercent = 100.0 * 4.0 / 4.5;

// The oversampling factor of a `quality` value.
std::uint32_t oversampling_factor(float quality) noexcept;
// The linear (small-signal) response of the wet path at `hz`, without the
// oversampler's delay, at host rate `fs`; `resonance` in percent.
std::complex<double> small_signal(double hz, double fs, std::uint32_t factor, double cutoff_hz, double resonance,
                                  int poles) noexcept;

}  // namespace ladder

}  // namespace sonora::native
