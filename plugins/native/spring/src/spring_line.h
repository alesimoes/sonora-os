// SPDX-License-Identifier: GPL-3.0-or-later
//
// One helical spring, as a loop: delay, a chain of stretched all-passes and
// a low-pass, fed back.
//
// The structure is the low-frequency chirp path of V. Valimaki, J. Parker and
// J. S. Abel, "Parametric Spring Reverberation Effect", JAES 58(7/8), 2010
// (dispersive all-passes after Abel, Berners, Costello and Smith, "Spring
// reverb emulation using dispersive allpass filters in a waveguide
// structure", AES 121st Convention, 2006). Each section is
// A(z) = (a1 + D(z)) / (1 + a1 D(z)), D(z) a delay of K = fs / (2 fc)
// samples: the group delay rises from K (1 - a1) / (1 + a1) at DC to
// K (1 + a1) / (1 - a1) at the transition frequency fc, so the high end of an
// echo arrives after the low end, the more so at every round trip. The
// constants are our own choice: nothing here is fitted to a unit.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/rt.h"

namespace sonora::native::spring {

struct SpringShape {
    double round_trip_s;   // at 1 kHz, dispersion included
    double transition_hz;  // fc: the top of the spring's band
    double dispersion;     // a1, 0..1
};

class SpringLine {
public:
    // Allocates for any shape at this rate up to kMaxRoundTripSeconds.
    void prepare(double sample_rate);
    // Retunes and clears. No allocation.
    void configure(const SpringShape& shape) noexcept SONORA_RT;
    void reset() noexcept SONORA_RT;
    // The loop gain that gives this reverberation time at 1 kHz: the loop's
    // low-pass takes some of each round trip, so the gain makes it up. Without
    // that the amp tank's 4.5 s was about 4.2 s.
    double gain_for(double t60_s) const noexcept SONORA_RT;
    // Samples before the first output, the all-passes' own delay apart.
    std::uint32_t delay_samples() const noexcept { return delay_; }
    float tick(float x, float gain) noexcept SONORA_RT;

    static constexpr std::uint32_t kSections = 80;
    static constexpr std::uint32_t kMaxStretch = 64;
    static constexpr double kMaxRoundTripSeconds = 0.06;

private:
    float disperse(float x) noexcept SONORA_RT;

    double rate_ = 48000.0;
    double round_trip_s_ = 0.04;
    double loss_ = 1.0;  // the low-pass's gain at 1 kHz
    dsp::DelayLine loop_;
    std::uint32_t delay_ = 1;
    // The sections' delayed values, kSections for each of the stretch_ steps.
    std::vector<float> ring_;
    std::vector<float> last_, out_;  // the fractional all-pass of each section
    std::uint32_t stretch_ = 1, pos_ = 0;
    float a1_ = 0.0f, a2_ = 0.0f;
    dsp::BiquadCoeffs low_pass_;
    dsp::BiquadState loop_low_pass_, pickup_low_pass_;
};

}  // namespace sonora::native::spring
