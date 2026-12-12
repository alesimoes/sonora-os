// SPDX-License-Identifier: GPL-3.0-or-later
//
// The synthesiser half of the mains hum remover (ADR-0370): one period of a
// harmonic series, held as a table and read at the tracker's phase.
//
// Why a table and not one oscillator per harmonic. A subtraction of N
// sinusoids costs N complex rotations per sample; the same sum is a periodic
// function of the phase, so one inverse FFT per hop builds the whole period
// and a sample then costs one interpolated read, whatever N is (133 harmonics
// of 60 Hz to 8 kHz, 160 of 50 Hz). Band-limiting is exact because the table
// is built from the harmonics themselves, never from a sampled waveform.
//
// Reading is 4-point cubic Hermite (Catmull-Rom), whose error at the
// highest harmonic (160 of a 4096-point table, 0.039 cycles per point) is
// below -80 dB, 50 dB under the 30 dB reduction bar. A new table fades in
// over a ramp, so a change in the coefficients (a hop's adaptation, a depth
// or taper change) never steps.
#pragma once

#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/dsp/fft.h"
#include "sonora/rt.h"

namespace sonora::dsp {

inline constexpr std::uint32_t kHumTableSize = 4096;

class HumSynth {
public:
    // Allocates three tables (the one being read, the one fading in, one
    // being built) and the FFT plan.
    bool prepare();
    // Silence, and no table fading in.
    void reset() noexcept;

    // Builds the period for harmonics 1..count (a[0] is harmonic 1, complex
    // amplitude c: the term is Re(c e^{j n phase})) and fades it in over
    // `ramp_samples` samples. Skipped (returns false) while the previous one
    // is still fading in. Audio-thread safe: no allocation.
    bool rebuild(const std::complex<double>* a, std::uint32_t count, std::uint32_t ramp_samples) noexcept SONORA_RT;

    // The same in two jobs of one 2048-point inverse each, so that a block
    // of the audio thread carries half of the work: the even points of the
    // period, then the odd ones (the 4096-point inverse of a spectrum that
    // stops far below 2048 is two 2048-point inverses, the second with each
    // bin turned by e^{j pi k / 2048}). begin_rebuild() copies `a`;
    // build_step() runs one job and returns true while one more is due, and
    // the table fades in after the last.
    bool begin_rebuild(const std::complex<double>* a, std::uint32_t count, std::uint32_t ramp_samples) noexcept SONORA_RT;
    bool build_step() noexcept SONORA_RT;
    bool building() const noexcept { return stage_ != 0; }

    // One sample at `phase` (cycles; any value, only the fraction is read).
    // Advances the fade by one sample.
    double next(double phase) noexcept SONORA_RT;
    // The same without advancing the fade (a second read at the same sample).
    double peek(double phase) const noexcept SONORA_RT;
    bool fading() const noexcept { return left_ != 0; }
    // True once any non-zero table was installed.
    bool active() const noexcept { return active_; }

private:
    static double read(const double* t, double phase) noexcept SONORA_RT;

    RealFft fft_;  // kHumTableSize / 2 points
    std::vector<double> table_[3];
    std::vector<double> half_;
    std::vector<std::complex<double>> spec_, pend_;
    std::uint32_t pend_n_ = 0, pend_ramp_ = 0, stage_ = 0;
    std::uint32_t cur_ = 0, nxt_ = 1;
    std::uint32_t left_ = 0, ramp_ = 0;
    bool active_ = false;
};

}  // namespace sonora::dsp
