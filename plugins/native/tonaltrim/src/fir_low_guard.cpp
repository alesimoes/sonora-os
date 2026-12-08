// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FIR applier's low guard (fir_applier.h, limit_low_boost): the realised
// response never rises above 0 dB from DC to zero_hz. Owner, 2026-12-08:
// the Finisher "adds 20, 30, up to about 60 Hz". Clamping the band gains is
// not enough: with a Hann-windowed frequency-sampling design (Oppenheim and
// Schafer, DTSP 3rd ed., section 7.5) the realised curve is the asked curve
// smoothed by the window's transform, whose main lobe is four design bins
// wide (190 Hz at 1024 taps, 750 Hz at 256), so a boost at 81-215 Hz
// reaches DC.
//
// No iteration on the audio thread (review of PR #1269: a first version
// redesigned up to 144 times per curve). The design is linear in the grid's
// linear gains, so the response at each check point (every 10 Hz up to
// zero_hz; the response cannot move faster than a bin) is a fixed linear
// map of them, computed once at limit_low_boost(). On the audio thread the
// guard evaluates that map, solves in closed form the largest common scale
// of the low grid points (at or under zero_hz) that holds every check at
// 0 dB, and designs once. When even the floor cannot (the leak is from
// boosts above), the low positive bands are dropped and the solve repeats;
// the last resort is a curve with no boost at all, whose response the
// window keeps within its ripple (~0.0004 dB) of 0 dB. Every outcome is
// checked against kLowGuardTolDb with the same exact map.
#include <algorithm>
#include <cmath>

#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/fir_applier.h"

namespace sonora::tonaltrim {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kCheckStepHz = 10.0;
constexpr std::uint32_t kMapExtraBins = 64;
}  // namespace

bool FirApplier::limit_low_boost(double zero_hz) {
    if (taps_ == 0 || !(zero_hz > 0.0)) return false;
    const double bin_hz = rate_ / taps_;
    const std::uint32_t grid = taps_ / 2 + 1;
    low_bins_ = static_cast<std::uint32_t>(std::floor(zero_hz / bin_hz)) + 1;
    low_checks_ = static_cast<std::uint32_t>(std::floor(zero_hz / kCheckStepHz)) + 1;
    // The fallback lowers only the bands whose leak can reach zero_hz: the
    // main lobe's half width is two bins.
    shrink_below_hz_ = zero_hz + 4.0 * bin_hz;
    map_bins_ = std::min(grid, low_bins_ + kMapExtraBins);
    resp_.assign(static_cast<std::size_t>(low_checks_) * map_bins_, {});
    // Each grid point alone through the same path as design_from_grid(),
    // then the DTFT of the windowed impulse at each check.
    std::vector<std::complex<double>> spec(grid);
    std::vector<double> imp(taps_), win(taps_);
    for (std::uint32_t k = 0; k < map_bins_; ++k) {
        std::fill(spec.begin(), spec.end(), std::complex<double>{});
        spec[k] = {1.0, 0.0};
        design_fft_.inverse(spec.data(), imp.data());
        for (std::uint32_t m = 0; m < taps_; ++m) win[m] = imp[(m + taps_ / 2) % taps_] * window_[m];
        for (std::uint32_t c = 0; c < low_checks_; ++c) {
            const double w = 2.0 * kPi * std::min(c * kCheckStepHz, zero_hz) / rate_;
            std::complex<double> h{};
            for (std::uint32_t m = 0; m < taps_; ++m) h += win[m] * std::polar(1.0, -w * m);
            resp_[static_cast<std::size_t>(c) * map_bins_ + k] = h;
        }
    }
    return true;
}

void FirApplier::grid_linear() noexcept SONORA_RT {
    for (std::uint32_t k = 0; k < map_bins_; ++k) lin_[k] = std::pow(10.0, grid_db_[k] / 20.0);
}

double FirApplier::low_peak_db() noexcept SONORA_RT {
    grid_linear();
    const std::size_t grid = map_bins_;
    double worst2 = 0.0;
    for (std::uint32_t c = 0; c < low_checks_; ++c) {
        const std::complex<double>* r = resp_.data() + c * grid;
        double re = 0.0, im = 0.0;
        for (std::size_t k = 0; k < grid; ++k) {
            re += r[k].real() * lin_[k];
            im += r[k].imag() * lin_[k];
        }
        worst2 = std::max(worst2, re * re + im * im);
    }
    return 10.0 * std::log10(worst2 + 1e-300);
}

bool FirApplier::solve_low_trim() noexcept SONORA_RT {
    grid_linear();
    const std::size_t grid = map_bins_;
    // s scales the low points' gains: |B_c + s L_c|^2 <= 1 at every check,
    // with s in [lo, 1]; the feasible set of each check is an interval.
    double lo = 0.0;
    for (std::uint32_t k = 0; k < low_bins_; ++k)
        lo = std::max(lo, std::pow(10.0, trim_floor_db_ / 20.0) / lin_[k]);
    double hi = 1.0;
    for (std::uint32_t c = 0; c < low_checks_; ++c) {
        const std::complex<double>* r = resp_.data() + c * grid;
        std::complex<double> b{}, l{};
        for (std::size_t k = 0; k < grid; ++k) (k < low_bins_ ? l : b) += r[k] * lin_[k];
        const double qa = std::norm(l), qb = 2.0 * (b.real() * l.real() + b.imag() * l.imag()), qc = std::norm(b) - 1.0;
        if (qa < 1e-30) {
            if (qc > 0.0) return false;
            continue;
        }
        const double disc = qb * qb - 4.0 * qa * qc;
        if (disc < 0.0) return false;
        const double root = std::sqrt(disc);
        const double s1 = (-qb - root) / (2.0 * qa), s2 = (-qb + root) / (2.0 * qa);
        hi = std::min(hi, s2);
        lo = std::max(lo, s1);
    }
    if (hi < lo || hi <= 0.0) return false;
    if (hi < 1.0) {
        // A hair under the bound, so rounding never lands the check on its far side.
        const double add = 20.0 * std::log10(hi * (1.0 - 1e-9));
        for (std::uint32_t k = 0; k < low_bins_; ++k) grid_db_[k] += add;
    }
    return true;
}

void FirApplier::design_guarded(std::array<double, kBands>& db, std::complex<double>* out) noexcept SONORA_RT {
    curve(db);
    if (low_checks_ != 0 && low_peak_db() > kLowGuardTolDb) {
        const auto centres = band_centres();
        bool held = solve_low_trim() && low_peak_db() <= kLowGuardTolDb;
        // The leak comes from boosts above the low points: drop those that
        // can reach zero_hz, then every boost (the window then keeps the
        // response within its ripple of 0 dB).
        for (int round = 0; round < 2 && !held; ++round) {
            for (std::uint32_t b = 0; b < kBands; ++b)
                if (db[b] > 0.0 && (round == 1 || centres[b] < shrink_below_hz_)) db[b] = 0.0;
            curve(db);
            held = low_peak_db() <= kLowGuardTolDb || (solve_low_trim() && low_peak_db() <= kLowGuardTolDb);
        }
    }
    design_from_grid(out);
}

}  // namespace sonora::tonaltrim
