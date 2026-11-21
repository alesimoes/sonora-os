// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which part of a take the Seat pass looks at (plan §12, "Bed render cost":
// the analysed region only, by default the densest vocal section, never the
// whole song). Offline only.
#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

namespace sonora::analyze::vocalglue {

// The start sample (a multiple of half a second) of the `seconds`-long window
// holding the most half-second blocks within 25 dB of the loudest block; the
// first such window on a tie. 0 when the take is not longer than the window.
inline std::size_t densest_start(const std::vector<float>& vocal, double rate, double seconds) {
    const std::size_t block = static_cast<std::size_t>(rate / 2.0);
    if (block == 0) return 0;
    const std::size_t blocks = vocal.size() / block;
    const std::size_t win = static_cast<std::size_t>(seconds * 2.0);
    if (blocks <= win) return 0;
    std::vector<double> ms(blocks, 0.0);
    double peak = 0.0;
    for (std::size_t b = 0; b < blocks; ++b) {
        double s = 0.0;
        for (std::size_t i = 0; i < block; ++i) s += double(vocal[b * block + i]) * double(vocal[b * block + i]);
        ms[b] = s / double(block);
        if (ms[b] > peak) peak = ms[b];
    }
    const double gate = peak * std::pow(10.0, -2.5);
    std::vector<int> loud(blocks, 0);
    for (std::size_t b = 0; b < blocks; ++b) loud[b] = (peak > 0.0 && ms[b] >= gate) ? 1 : 0;
    int cur = 0;
    for (std::size_t b = 0; b < win; ++b) cur += loud[b];
    int best = cur;
    std::size_t at = 0;
    for (std::size_t b = win; b < blocks; ++b) {
        cur += loud[b] - loud[b - win];
        if (cur > best) {
            best = cur;
            at = b - win + 1;
        }
    }
    return at * block;
}

}  // namespace sonora::analyze::vocalglue
