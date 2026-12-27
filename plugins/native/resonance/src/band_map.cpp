// SPDX-License-Identifier: GPL-3.0-or-later
#include "band_map.h"

#include <algorithm>
#include <cmath>

namespace sonora::native::resonance {

namespace {
constexpr double kTopHz = 20000.0;
constexpr double kBandRatio = 0.029302236643492;  // 2^(1/24) - 1
constexpr double kHalfOctave = 1.4142135623730951;
constexpr std::uint32_t kMinBands = 32;
}  // namespace

bool BandMap::prepare(double rate, std::uint32_t fft_size) {
    bin_hz_ = rate / fft_size;
    const std::uint32_t half = fft_size / 2;
    const auto top = std::min(half - 1, static_cast<std::uint32_t>(kTopHz / bin_hz_));
    edge_.assign(1, 1);
    while (edge_.back() <= top) {
        const std::uint32_t k = edge_.back();
        const auto width = std::max(1u, static_cast<std::uint32_t>(k * kBandRatio + 0.5));
        edge_.push_back(std::min(k + width, half));
    }
    const std::uint32_t n = static_cast<std::uint32_t>(edge_.size()) - 1;
    centre_.assign(n, 0.0);
    if (n < kMinBands) return false;
    inv_count_.assign(n, 0.0);
    log2_hz_.assign(n, 0.0);
    around_lo_.assign(n, 0);
    around_hi_.assign(n, 0);
    for (std::uint32_t b = 0; b < n; ++b) {
        centre_[b] = 0.5 * (edge_[b] + edge_[b + 1] - 1);
        inv_count_[b] = 1.0 / (edge_[b + 1] - edge_[b]);
        log2_hz_[b] = std::log2(centre_[b] * bin_hz_);
    }
    for (std::uint32_t b = 0; b < n; ++b) {
        std::uint32_t lo = b, hi = b;
        while (lo > 0 && centre_[lo - 1] >= centre_[b] / kHalfOctave) --lo;
        while (hi + 1 < n && centre_[hi + 1] <= centre_[b] * kHalfOctave) ++hi;
        around_lo_[b] = lo;
        around_hi_[b] = hi;
    }
    at_bin_.assign(half + 1, {});
    for (std::uint32_t k = 0; k <= half; ++k) at_bin_[k] = between(k);
    return true;
}

double BandMap::hz(std::uint32_t b) const noexcept { return centre_[b] * bin_hz_; }

Between BandMap::at_hz(double hz) const noexcept { return between(hz / bin_hz_); }

Between BandMap::between(double bin) const noexcept {
    const std::uint32_t n = bands();
    if (bin <= centre_[0]) return {0, 0.0};
    if (bin >= centre_[n - 1]) return {n - 2, 1.0};
    const auto above = std::upper_bound(centre_.begin(), centre_.end(), bin);
    const auto b = static_cast<std::uint32_t>(above - centre_.begin()) - 1;
    return {b, (bin - centre_[b]) / (centre_[b + 1] - centre_[b])};
}

}  // namespace sonora::native::resonance
