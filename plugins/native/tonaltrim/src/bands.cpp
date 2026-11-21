// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/bands.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace sonora::tonaltrim {

double erb_number(double hz) noexcept { return 21.4 * std::log10(1.0 + 0.00437 * hz); }

double erb_number_to_hz(double erbn) noexcept {
    return (std::pow(10.0, erbn / 21.4) - 1.0) / 0.00437;
}

std::array<double, kBands> band_centres() noexcept {
    std::array<double, kBands> c{};
    const double e0 = erb_number(kLowestCentreHz);
    const double e1 = erb_number(kHighestCentreHz);
    for (std::uint32_t b = 0; b < kBands; ++b)
        c[b] = erb_number_to_hz(e0 + (e1 - e0) * b / (kBands - 1));
    c[0] = kLowestCentreHz;
    c[kBands - 1] = kHighestCentreHz;
    return c;
}

double attack_seconds(double centre_hz) noexcept SONORA_RT {
    // Piecewise in log f through (60 Hz, 40 ms), (100 Hz, 20 ms),
    // (1 kHz, 5 ms): faster gain moves on low bands are heard as AM
    // distortion (research note 2026-11-21).
    double t;
    if (centre_hz <= 60.0) {
        t = 0.040;
    } else if (centre_hz <= 100.0) {
        const double u = std::log(centre_hz / 60.0) / std::log(100.0 / 60.0);
        t = 0.040 + u * (0.020 - 0.040);
    } else if (centre_hz < 1000.0) {
        const double u = std::log(centre_hz / 100.0) / std::log(10.0);
        t = 0.020 + u * (0.005 - 0.020);
    } else {
        t = 0.005;
    }
    return std::max(t, 2.0 / centre_hz);
}

namespace {

// The pink reference: 1/f down to 10 Hz and flat below, where generators
// and programme alike stop rising (ADR-0333 §6: an assumption about the
// input under 30 Hz, which the lowest band's leakage depends on).
constexpr double kPinkFloorHz = 10.0;
constexpr int kKernelSpan = 8;   // bins each side: Hann sidelobes are < -80 dB there
constexpr int kKernelSteps = 32;  // per bin

double pink_density(double hz) noexcept { return 1.0 / std::max(std::fabs(hz), kPinkFloorHz); }

// |W(nu)|^2 of the periodic Hann window of n points, nu in bins: the window
// is 0.5 - 0.25 e^{+j..} - 0.25 e^{-j..}, so its transform is three shifted
// Dirichlet kernels R(nu) = e^{-j pi nu (n-1)/n} sin(pi nu) / sin(pi nu / n).
double hann_power(double nu, std::uint32_t n) noexcept {
    const double pi = 3.14159265358979323846;
    auto r = [n, pi](double v) {
        const double den = std::sin(pi * v / n);
        const double mag = std::fabs(den) < 1e-12 ? static_cast<double>(n) : std::sin(pi * v) / den;
        const double ph = -pi * v * (n - 1.0) / n;
        return std::complex<double>(mag * std::cos(ph), mag * std::sin(ph));
    };
    const std::complex<double> w = 0.5 * r(nu) - 0.25 * r(nu - 1.0) - 0.25 * r(nu + 1.0);
    return std::norm(w);
}

// The expected periodogram of the pink density at bin k: the density seen
// through the window's power kernel (both spectral sides, so the leakage
// from around DC into the lowest bins is counted), normalised so that a
// flat density reads itself.
double pink_bin(std::uint32_t k, double df, const std::vector<double>& kernel) noexcept {
    double acc = 0.0, norm = 0.0;
    for (int j = -kKernelSpan * kKernelSteps; j <= kKernelSpan * kKernelSteps; ++j) {
        const double w = kernel[static_cast<std::size_t>(j + kKernelSpan * kKernelSteps)];
        acc += w * pink_density((k + static_cast<double>(j) / kKernelSteps) * df);
        norm += w;
    }
    return acc / norm;
}

}  // namespace

bool BandTable::build(double rate, std::uint32_t n) {
    if (n < 64 || (n & (n - 1)) != 0 || !(rate > 0.0)) return false;
    centre_hz = band_centres();
    const double df = rate / n;
    const std::uint32_t last_bin = n / 2 - 1;
    const double e0 = erb_number(kLowestCentreHz);
    const double spacing = (erb_number(kHighestCentreHz) - e0) / (kBands - 1);
    weights.clear();
    std::vector<double> kernel(2 * kKernelSpan * kKernelSteps + 1);
    for (std::size_t j = 0; j < kernel.size(); ++j)
        kernel[j] = hann_power(static_cast<double>(static_cast<int>(j) - kKernelSpan * kKernelSteps) / kKernelSteps, n);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double eb = erb_number(centre_hz[b]);
        const double lo_hz = erb_number_to_hz(std::max(0.0, eb - spacing));
        const double hi_hz = erb_number_to_hz(eb + spacing);
        auto first = static_cast<std::uint32_t>(std::max(1.0, std::ceil(lo_hz / df)));
        auto last = static_cast<std::uint32_t>(std::min<double>(last_bin, std::floor(hi_hz / df)));
        offset[b] = static_cast<std::uint32_t>(weights.size());
        double sw = 0.0, sw2 = 0.0, ref = 0.0;
        std::uint32_t count = 0;
        for (std::uint32_t k = first; k <= last && first <= last; ++k) {
            const double w = 1.0 - std::fabs(erb_number(k * df) - eb) / spacing;
            weights.push_back(w > 0.0 ? w : 0.0);
            sw += weights.back();
            sw2 += weights.back() * weights.back();
            ref += weights.back() * pink_bin(k, df, kernel);
            ++count;
        }
        if (sw <= 0.0) {
            // A band narrower than a bin (30 Hz in a 1024-point window at
            // 48 kHz is under one bin): the nearest bin stands for it.
            weights.resize(offset[b]);
            first = static_cast<std::uint32_t>(std::clamp(std::lround(centre_hz[b] / df), 1L,
                                                          static_cast<long>(last_bin)));
            weights.push_back(1.0);
            sw = sw2 = 1.0;
            ref = pink_bin(first, df, kernel);
            count = 1;
        }
        first_bin[b] = first;
        bin_count[b] = count;
        pink_ref[b] = ref;
        bins_eff[b] = std::max(1.0, (sw * sw / sw2) / 1.5);
    }
    return true;
}

}  // namespace sonora::tonaltrim
