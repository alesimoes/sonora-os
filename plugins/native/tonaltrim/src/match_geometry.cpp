// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/match_geometry.h"

#include <cmath>

namespace sonora::tonaltrim {

namespace {

// The power of two nearest base * scale in the log domain, never under base
// and never over cap.
std::uint32_t scaled_pow2(std::uint32_t base, double scale, std::uint32_t cap) noexcept {
    std::uint32_t n = base;
    while (n < cap && n * 1.41421356237 < base * scale) n *= 2;
    return n;
}

}  // namespace

std::uint32_t match_grid_size(const MatchGridSpec& s) noexcept {
    if (!(s.high_hz > s.low_hz) || !(s.low_hz > 0.0) || s.points_per_octave == 0) return 0;
    return static_cast<std::uint32_t>(std::log2(s.high_hz / s.low_hz) * s.points_per_octave) + 1;
}

bool build_match_grid(const MatchGridSpec& s, std::vector<double>& hz) {
    const std::uint32_t n = match_grid_size(s);
    if (n < 2 || n > kMatchMaxGridPoints) return false;
    hz.assign(n, 0.0);
    const double ratio = s.high_hz / s.low_hz;
    for (std::uint32_t i = 0; i < n; ++i) hz[i] = s.low_hz * std::pow(ratio, static_cast<double>(i) / (n - 1));
    return true;
}

bool make_match_geometry(double rate, MatchGeometry& g) noexcept {
    if (!(rate >= 8000.0 && rate <= 384000.0)) return false;
    const double scale = rate / 48000.0;
    g.rate = rate;
    g.analysis_n = scaled_pow2(16384, scale, 65536);
    g.hop = g.analysis_n / 2;
    g.taps = scaled_pow2(8192, scale, 32768);
    g.partition = 256;
    g.latency = g.taps / 2;
    return true;
}

}  // namespace sonora::tonaltrim
