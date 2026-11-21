// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/bands.h"

#include <algorithm>
#include <cmath>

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

// The expected Hann periodogram of a 1/f density at bin k: the main lobe
// takes a quarter of the power of each neighbour bin (|W(+-1)|^2 / |W(0)|^2
// = 0.25 for Hann). Bin 0 counts as half a bin wide.
double pink_bin(std::uint32_t k, double df) noexcept {
    auto s = [df](std::uint32_t j) { return 1.0 / (j == 0 ? 0.5 * df : j * df); };
    return (0.25 * s(k - 1) + s(k) + 0.25 * s(k + 1)) / 1.5;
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
            ref += weights.back() * pink_bin(k, df);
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
            ref = pink_bin(first, df);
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
