// SPDX-License-Identifier: GPL-3.0-or-later
//
// The high shelves of AS Air, matched to the analog prototype of
// common/dsp/biquad.h at any corner, including one above Nyquist, which no
// closed-form design there accepts (design_matched clamps it to 0.49 fs).
//
// Below 0.2 fs: design_matched (Vicanek 2016). Above: with t = tan^2(w/2),
// the squared magnitude of any biquad with unity DC gain is
//   (1 + b1 t + b2 t^2) / (1 + a1 t + a2 t^2),
// linear in the four unknowns once multiplied out, so they are fitted to the
// prototype by weighted least squares on 48 frequencies up to 0.47 fs,
// reweighted 6 times (C. K. Sanathanan and J. Koerner, IEEE Trans. Automatic
// Control 8(1), 1963), and factored into the minimum-phase filter. Where the
// prototype is close to first order the second-order fit is not realisable,
// and a first-order one is used.
//
// Offline check of these equations (Python, not this code), 44.1 to 192 kHz,
// corners 2.5 to 40 kHz, Q 0.3 to 1.4, up to 15 dB: within 0.6 dB of the
// prototype up to 20 kHz (0.45 fs when lower). The suite holds the processor
// to its own bar.
//
// No allocation, no lock: design() runs on the audio thread.
#pragma once

#include <array>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::air {

class ShelfDesigner {
public:
    static constexpr int kPoints = 48;

    void prepare(double sample_rate) noexcept;
    // gain_db >= 0 (a negative gain is the matched design's, below 0.2 fs
    // only in practice); 0 dB is exactly unity.
    dsp::BiquadCoeffs design(double freq_hz, double q, double gain_db) const noexcept SONORA_RT;

private:
    double rate_ = 48000.0;
    std::array<double, kPoints> hz_{};
    std::array<double, kPoints> t_{};
};

}  // namespace sonora::native::air
