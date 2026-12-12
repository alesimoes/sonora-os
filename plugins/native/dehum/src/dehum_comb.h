// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the editor's comb window shows: the level removed at each harmonic,
// binned on a linear 0 - 8 kHz axis (a bin of 62.5 Hz holds one or, at 50 Hz,
// now and then two harmonics: the larger is kept). The editor places a tick at
// n x f0 from the f0 meter and reads its height from the bin.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sonora/native/dehum.h"
#include "sonora/rt.h"

namespace sonora::native::dehum {

struct Comb {
    float db[kCombPoints];

    void clear() noexcept {
        std::fill(db, db + kCombPoints, kCombFloorDb);
    }
    // Harmonic n at f0 with the amplitude removed (linear, peak).
    void add(double f0, std::uint32_t n, double amplitude) noexcept SONORA_RT {
        const double hz = f0 * n;
        if (hz >= kCombMaxHz || !(amplitude > 0.0)) return;
        const auto bin = static_cast<std::uint32_t>(hz / kCombMaxHz * kCombPoints);
        const float level = static_cast<float>(20.0 * std::log10(amplitude));
        db[bin] = std::max(db[bin], std::max(level, kCombFloorDb));
    }
};

// Harmonics 1..n that fit under `top_hz` (and 0.45 of the rate): the top
// harmonic may sit a quarter of f0 above, so "up to 8 kHz" includes the
// 160th of 50.004 Hz.
inline std::uint32_t harmonics_under(double f0, double top_hz, double rate, std::uint32_t cap) noexcept SONORA_RT {
    if (!(f0 > 1.0)) return 0;
    const double limit = std::min(top_hz, 0.45 * rate) + 0.25 * f0;
    const double n = std::floor(limit / f0);
    return n < 1.0 ? 0u : (n > cap ? cap : static_cast<std::uint32_t>(n));
}

// Depth at harmonic n as a share of the full depth: the taper takes
// `taper_db_per_oct` per octave off the depth above 2 kHz.
inline double depth_share(double depth_db, double taper_db_per_oct, double hz) noexcept SONORA_RT {
    if (depth_db < 0.01 || taper_db_per_oct <= 0.0 || hz <= 2000.0) return 1.0;
    const double eff = std::max(0.0, depth_db - taper_db_per_oct * std::log2(hz / 2000.0));
    return (1.0 - std::pow(10.0, -eff / 20.0)) / (1.0 - std::pow(10.0, -depth_db / 20.0));
}

}  // namespace sonora::native::dehum
