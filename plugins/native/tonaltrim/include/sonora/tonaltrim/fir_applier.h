// SPDX-License-Identifier: GPL-3.0-or-later
//
// Applies the 24 band gains as one linear-phase FIR, rebuilt every hop
// (ADR-0333 §5):
// - the gains become a smooth curve, monotone cubic in log f (F. N.
//   Fritsch and J. Butland, "A method for constructing local monotone
//   piecewise cubic interpolants", SIAM J. Sci. Stat. Comput. 5, 1984), so
//   the curve never overshoots its neighbouring band values;
// - zero-phase frequency sampling on a taps-point grid, the impulse
//   Hann-windowed and delayed by taps / 2 (window method; A. V. Oppenheim and
//   R. W. Schafer, *Discrete-Time Signal Processing*, 3rd ed., §7.5): exact
//   linear phase, so L and R (or M and S) never shift against each other;
// - overlap-save fast convolution (ibid. §8.7.3) of each hop;
// - when the curve changed, the hop is filtered by the old and the new FIR
//   and crossfaded linearly over the hop: both share the delay taps / 2, so
//   the fade is a smooth gain change, not a phase jump (the zipper test).
// A slot is one gain curve (linked: 1; M/S: 2); several channels may share it.
#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/dsp/fft.h"
#include "sonora/rt.h"
#include "sonora/tonaltrim/config.h"

namespace sonora::tonaltrim {

inline constexpr std::uint32_t kMaxSlots = 2;

class FirApplier {
public:
    // Allocates every buffer and both FFT plans.
    bool prepare(double rate, std::uint32_t taps, std::uint32_t conv_n, std::uint32_t hop);
    // Every slot back to 0 dB, no fade pending.
    void reset() noexcept SONORA_RT;

    // Next hop's curve for a slot. A curve equal to the current one (exact
    // compare) costs nothing and fades nothing.
    void set_gains(std::uint32_t slot, const std::array<double, kBands>& db) noexcept SONORA_RT;
    // seg: the conv_n newest samples of the (delayed) channel, oldest
    // first. out: this hop's hop samples, delayed by taps / 2.
    void apply(std::uint32_t slot, const double* seg, double* out) noexcept SONORA_RT;
    // After every channel of the hop: the new curves become current.
    void commit() noexcept SONORA_RT;

    // The designed magnitude (linear) at a frequency, through the FFT of
    // the current FIR (tests: ripple, clamp of the realised curve).
    double magnitude_at(std::uint32_t slot, double hz) const noexcept;
    std::uint32_t taps() const noexcept { return taps_; }

    // Optional, after prepare() (allocates): from then on the REALISED
    // response stays at or under 0 dB (kLowGuardTolDb) from DC to zero_hz,
    // whatever the band gains ask; cuts pass. A window-method FIR resolves
    // about four of its bins (rate / taps each), so a boost asked at 81 or
    // 142 Hz spreads down to DC however the bands are clamped; the guard
    // measures the designed response there and cuts the design grid's
    // lowest points until it holds (the Finisher, ADR-0356 section 9).
    // Tonal Trim never calls it and designs exactly as before.
    bool limit_low_boost(double zero_hz);

private:
    struct Slot {
        std::array<double, kBands> cur_db{};
        std::array<double, kBands> next_db{};
        bool fading = false;
        std::vector<std::complex<double>> cur;   // conv_n / 2 + 1
        std::vector<std::complex<double>> next;
    };
    void design(const std::array<double, kBands>& db, std::complex<double>* out) noexcept SONORA_RT;
    void design_once(const std::array<double, kBands>& db, std::complex<double>* out) noexcept SONORA_RT;
    // design_once() split in two: the curve (curve()) is on grid_db_, this
    // designs from it.
    void design_from_grid(std::complex<double>* out) noexcept SONORA_RT;
    void curve(const std::array<double, kBands>& db) noexcept SONORA_RT;
    // fir_low_guard.cpp: design_once() under the low guard, one design
    // whatever the curve; may lower db's low positive bands when trimming
    // the grid's low points cannot hold the guard.
    void design_guarded(std::array<double, kBands>& db, std::complex<double>* out) noexcept SONORA_RT;
    // On grid_db_: the realised response's peak (dB) over the checks.
    double low_peak_db() noexcept SONORA_RT;
    // On grid_db_: scales the low points' linear gains by the largest
    // s <= 1 that keeps every check at or under 0 dB. False when no s in
    // [floor, 1] does.
    bool solve_low_trim() noexcept SONORA_RT;
    void grid_linear() noexcept SONORA_RT;
    void filter(const std::complex<double>* h, double* y) noexcept SONORA_RT;

    double rate_ = 48000.0;
    std::uint32_t taps_ = 0, conv_n_ = 0, hop_ = 0;
    std::array<double, kBands> log_centre_{};
    // Per design-grid point (taps / 2 + 1): the segment of the band curve
    // it falls in and its log frequency.
    std::vector<std::uint32_t> grid_seg_;
    std::vector<double> grid_logf_;
    std::vector<double> grid_db_;
    std::vector<double> window_;  // Hann over -taps/2 .. taps/2 - 1
    dsp::RealFft design_fft_;    // taps
    dsp::RealFft conv_fft_;      // conv_n
    std::vector<std::complex<double>> design_spec_;
    std::vector<double> design_imp_;
    std::vector<double> padded_;
    std::vector<std::complex<double>> x_spec_;
    std::vector<std::complex<double>> y_spec_;
    std::vector<double> y_old_, y_new_;
    std::array<Slot, kMaxSlots> slots_;
    // The low guard (limit_low_boost): off while low_checks_ == 0.
    double trim_floor_db_ = 0.0;   // no trimmed point goes under it
    std::uint32_t low_bins_ = 0;   // design-grid points at or under zero_hz
    std::uint32_t low_checks_ = 0;
    double shrink_below_hz_ = 0.0;
    // The design is linear in the grid's linear gains: check c realises
    // sum_k resp_[c * grid + k] * lin_[k], exactly (the windowed inverse
    // FFT and the DTFT are both linear). Filled once by limit_low_boost().
    // Only the map_bins_ lowest grid points: a Hann window's transform
    // falls as 1/k^3, so a point 64 bins away moves a check by under 1e-4
    // of its gain, inside kLowGuardTolDb (the test measures the realised
    // response, not the map). Keeps the guard to a few hundred operations.
    std::uint32_t map_bins_ = 0;
    std::vector<std::complex<double>> resp_;
    std::vector<double> lin_;  // the grid's linear gains, per evaluation
};

inline constexpr double kLowGuardTolDb = 0.01;

}  // namespace sonora::tonaltrim
