// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Notch engine (ADR-0370): a bank of narrow resonators, one per harmonic
// of the mains, whose outputs are subtracted from the input. It needs only
// the mains frequency, so it works from the first sample of a chosen mains and
// is the reference the Track engine is compared with. Being a filter it
// rings (a 2 Hz notch has a time constant near 160 ms) and it takes a note
// that sits on a harmonic with it; that is what Track is for.
//
// Structure. Each resonator is a complex one-pole, z <- p z + (1 - r) x with
// p = r e^{j 2 pi n f0 / fs} and r = exp(-pi width / fs): unity gain and zero
// phase at its centre, -3 dB bandwidth `width`. For a real input 2 Re(z) is
// the matching band-pass. Subtracting g_n 2 Re(z_n) leaves 1 - g_n at the
// centre, so a depth of D dB is g = 1 - 10^(-D/20) and the notch has finite
// depth, not a null. The bank is in parallel, not a cascade, so the loop over
// harmonics has no dependence between iterations; the skirts of the others
// add only quadrature terms that cancel by symmetry.
#pragma once

#include <cstdint>
#include <vector>

#include "dehum_comb.h"
#include "dehum_finder.h"

namespace sonora::native::dehum {

// The bank is a resonator per harmonic: 160 of them at 48 kHz stereo cost
// 87 us a block (p50, measured), over class B's 60 us p99.9. 32 harmonics
// (to 1.9 kHz at 60 Hz, 1.6 kHz at 50 Hz) fit; above that Track is the engine
// (ADR-0370).
constexpr std::uint32_t kNotchMaxHarmonics = 32;

struct NotchSettings {
    double top_hz = 8000.0, depth_db = 30.0, taper_db_per_oct = 0.0, width_hz = 2.0;
};

class NotchStage {
public:
    bool prepare(double sample_rate, std::uint32_t channels);
    void reset() noexcept SONORA_RT;
    // beta0/beta1 scale the removal like the depth smoothing of the Track
    // engine (relative to the full depth of `s`).
    void render(const HumFinder& finder, const NotchSettings& s, const float* const* in, float* const* out,
                std::uint32_t frames, double beta0, double beta1, bool listen) noexcept SONORA_RT;
    const Comb& comb() const noexcept { return comb_; }

private:
    void design(double f0, const NotchSettings& s) noexcept;
    void move_gains() noexcept;

    double fs_ = 48000.0;
    std::uint32_t ch_ = 0, n_ = 0, n_target_ = 0;
    bool fresh_ = true;
    std::vector<double> re_[2], im_[2];
    // g2_ is what the loop uses and moves toward gt_ a step per call: a
    // harmonic that Top leaves out fades over about 10 ms instead of
    // stepping out of the sum.
    std::vector<double> cr_, sr_, g2_, gt_;
    double kin_ = 0.0, f0_ = 0.0, full_ = 1.0;
    NotchSettings built_;
    Comb comb_;
};

}  // namespace sonora::native::dehum
