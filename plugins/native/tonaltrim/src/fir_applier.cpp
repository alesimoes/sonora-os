// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/fir_applier.h"

#include <algorithm>
#include <cmath>

#include "sonora/tonaltrim/bands.h"

namespace sonora::tonaltrim {

namespace {
constexpr double kPi = 3.14159265358979323846;
}  // namespace

bool FirApplier::prepare(double rate, std::uint32_t taps, std::uint32_t conv_n, std::uint32_t hop) {
    if (taps < 8 || conv_n < hop + taps - 1 || !design_fft_.prepare(taps) || !conv_fft_.prepare(conv_n))
        return false;
    rate_ = rate;
    taps_ = taps;
    conv_n_ = conv_n;
    hop_ = hop;
    const auto centres = band_centres();
    for (std::uint32_t b = 0; b < kBands; ++b) log_centre_[b] = std::log(centres[b]);
    const std::uint32_t grid = taps / 2 + 1;
    grid_seg_.assign(grid, 0);
    grid_logf_.assign(grid, 0.0);
    grid_db_.assign(grid, 0.0);
    for (std::uint32_t k = 0; k < grid; ++k) {
        const double f = std::max(k * rate / taps, 1.0);
        grid_logf_[k] = std::log(f);
        std::uint32_t s = 0;
        while (s + 2 < kBands && grid_logf_[k] > log_centre_[s + 1]) ++s;
        grid_seg_[k] = s;
    }
    window_.assign(taps, 0.0);
    for (std::uint32_t m = 0; m < taps; ++m) {
        const double n = static_cast<double>(m) - taps / 2.0;
        window_[m] = 0.5 + 0.5 * std::cos(2.0 * kPi * n / taps);
    }
    design_spec_.assign(grid, {});
    design_imp_.assign(taps, 0.0);
    trim_db_.assign(grid, 0.0);
    low_bins_ = low_checks_ = 0;
    padded_.assign(conv_n, 0.0);
    x_spec_.assign(conv_n / 2 + 1, {});
    y_spec_.assign(conv_n / 2 + 1, {});
    y_old_.assign(conv_n, 0.0);
    y_new_.assign(conv_n, 0.0);
    for (Slot& s : slots_) {
        s.cur.assign(conv_n / 2 + 1, {});
        s.next.assign(conv_n / 2 + 1, {});
    }
    reset();
    return true;
}

void FirApplier::reset() noexcept SONORA_RT {
    for (Slot& s : slots_) {
        s.cur_db.fill(0.0);
        s.next_db.fill(0.0);
        s.fading = false;
        design(s.cur_db, s.cur.data());
        std::copy(s.cur.begin(), s.cur.end(), s.next.begin());
    }
}

void FirApplier::curve(const std::array<double, kBands>& db) noexcept SONORA_RT {
    // Fritsch-Butland slopes: the harmonic mean of the neighbouring secants,
    // zero at a local extremum, so no segment leaves [y_b, y_b+1].
    std::array<double, kBands - 1> secant{};
    for (std::uint32_t b = 0; b + 1 < kBands; ++b)
        secant[b] = (db[b + 1] - db[b]) / (log_centre_[b + 1] - log_centre_[b]);
    std::array<double, kBands> slope{};
    slope[0] = secant[0];
    slope[kBands - 1] = secant[kBands - 2];
    for (std::uint32_t b = 1; b + 1 < kBands; ++b) {
        const double a = secant[b - 1], c = secant[b];
        slope[b] = a * c <= 0.0 ? 0.0 : 2.0 * a * c / (a + c);
    }
    // The end slopes may not exceed three secants (monotonicity, ibid.).
    for (std::uint32_t e : {0u, kBands - 1}) {
        const double s = secant[e == 0 ? 0 : kBands - 2];
        if (slope[e] * s <= 0.0) slope[e] = 0.0;
        else if (std::fabs(slope[e]) > 3.0 * std::fabs(s)) slope[e] = 3.0 * s;
    }
    for (std::size_t k = 0; k < grid_db_.size(); ++k) {
        const double x = grid_logf_[k];
        if (x <= log_centre_[0]) {
            grid_db_[k] = db[0];
            continue;
        }
        if (x >= log_centre_[kBands - 1]) {
            grid_db_[k] = db[kBands - 1];
            continue;
        }
        const std::uint32_t s = grid_seg_[k];
        const double h = log_centre_[s + 1] - log_centre_[s];
        const double t = (x - log_centre_[s]) / h;
        const double t2 = t * t, t3 = t2 * t;
        grid_db_[k] = (2 * t3 - 3 * t2 + 1) * db[s] + (t3 - 2 * t2 + t) * h * slope[s] +
                      (-2 * t3 + 3 * t2) * db[s + 1] + (t3 - t2) * h * slope[s + 1];
    }
}

void FirApplier::design_once(const std::array<double, kBands>& db, std::complex<double>* out) noexcept SONORA_RT {
    curve(db);
    for (std::uint32_t k = 0; k < low_bins_; ++k)
        if (trim_db_[k] != 0.0) grid_db_[k] = std::max(grid_db_[k] + trim_db_[k], trim_floor_db_);
    for (std::size_t k = 0; k < grid_db_.size(); ++k)
        design_spec_[k] = {std::pow(10.0, grid_db_[k] / 20.0), 0.0};
    design_fft_.inverse(design_spec_.data(), design_imp_.data());
    // Zero phase, circular around 0: take -taps/2 .. taps/2-1, window it,
    // and place it at 0 .. taps-1, i.e. delayed by taps / 2.
    std::fill(padded_.begin(), padded_.end(), 0.0);
    for (std::uint32_t m = 0; m < taps_; ++m) {
        const std::uint32_t src = (m + taps_ / 2) % taps_;
        padded_[m] = design_imp_[src] * window_[m];
    }
    conv_fft_.forward(padded_.data(), out);
}

void FirApplier::design(const std::array<double, kBands>& db, std::complex<double>* out) noexcept SONORA_RT {
    double limit = 0.0;
    for (double g : db) limit = std::max(limit, std::fabs(g));
    std::array<double, kBands> scaled = db;
    std::fill(trim_db_.begin(), trim_db_.end(), 0.0);
    // The guard's cuts stay inside the curve's own +-limit, so the ceiling
    // check below is not tripped by them.
    trim_floor_db_ = -limit;
    // The window's ripple can lift a sharp curve (a +-3 dB zigzag) past
    // its own band values by ~0.0004 dB. The ceiling is on what is
    // applied, so when the realised response (on the conv_n grid, 2x
    // oversampled against the taps) leaves +-limit, the curve is scaled
    // down by the overshoot and redesigned; bounded, and rare.
    for (int pass = 0; pass < 4; ++pass) {
        design_guarded(scaled, out);
        if (limit <= 0.0) return;
        double peak2 = 1.0, floor2 = 1.0;
        for (std::uint32_t k = 0; k <= conv_n_ / 2; ++k) {
            const double m2 = std::norm(out[k]);
            peak2 = std::max(peak2, m2);
            floor2 = std::min(floor2, m2);
        }
        const double worst = std::max(10.0 * std::log10(peak2), -10.0 * std::log10(floor2));
        if (worst <= limit + 1e-9) return;  // rounding, not ripple
        const double shrink = limit / worst * (1.0 - 1e-6);
        for (double& g : scaled) g *= shrink;
    }
}

void FirApplier::set_gains(std::uint32_t slot, const std::array<double, kBands>& db) noexcept SONORA_RT {
    Slot& s = slots_[slot];
    if (db == s.cur_db) {
        s.fading = false;
        return;
    }
    s.next_db = db;
    design(db, s.next.data());
    s.fading = true;
}

void FirApplier::filter(const std::complex<double>* h, double* y) noexcept SONORA_RT {
    // Spelled out: std::complex's operator* goes through the C99 Annex G
    // NaN-recovery routine (__muldc3) without -ffast-math, several times
    // slower; the inputs here are finite (the FIFO zeroes non-finite input).
    for (std::uint32_t k = 0; k <= conv_n_ / 2; ++k) {
        const double ar = x_spec_[k].real(), ai = x_spec_[k].imag();
        const double br = h[k].real(), bi = h[k].imag();
        y_spec_[k] = {ar * br - ai * bi, ar * bi + ai * br};
    }
    conv_fft_.inverse(y_spec_.data(), y);
}

void FirApplier::apply(std::uint32_t slot, const double* seg, double* out) noexcept SONORA_RT {
    Slot& s = slots_[slot];
    std::copy(seg, seg + conv_n_, padded_.begin());
    conv_fft_.forward(padded_.data(), x_spec_.data());
    filter(s.cur.data(), y_old_.data());
    // Overlap-save: the last hop outputs are free of circular wrap since
    // conv_n >= hop + taps - 1.
    const double* yo = y_old_.data() + (conv_n_ - hop_);
    if (!s.fading) {
        std::copy(yo, yo + hop_, out);
        return;
    }
    filter(s.next.data(), y_new_.data());
    const double* yn = y_new_.data() + (conv_n_ - hop_);
    for (std::uint32_t i = 0; i < hop_; ++i) {
        const double r = static_cast<double>(i + 1) / hop_;
        out[i] = yo[i] + r * (yn[i] - yo[i]);
    }
}

void FirApplier::commit() noexcept SONORA_RT {
    for (Slot& s : slots_) {
        if (!s.fading) continue;
        s.cur_db = s.next_db;
        std::swap(s.cur, s.next);  // vectors' buffers swap, nothing allocates
        s.fading = false;
    }
}

double FirApplier::magnitude_at(std::uint32_t slot, double hz) const noexcept {
    const double bin = hz * conv_n_ / rate_;
    const auto k = static_cast<std::size_t>(std::lround(bin));
    return std::abs(slots_[slot].cur[std::min<std::size_t>(k, conv_n_ / 2)]);
}

}  // namespace sonora::tonaltrim
