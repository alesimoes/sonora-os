// SPDX-License-Identifier: GPL-3.0-or-later
#include "detector.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::resonance {

namespace {
// Bands of surroundings each side beyond the triangle, at least: at the bottom
// of the axis a half octave is only a few bins, and a comparison with nothing
// would call every band a resonance.
constexpr std::uint32_t kMinAround = 4;
// The surroundings are taken as no lower than 40 dB under the band: a lone
// tone over silence is a large excess, not an infinite one.
constexpr double kAroundFloor = 1e-4;
// A limit fades in over 1/6 octave outside it, so it is no edge in the gain.
constexpr double kLimitSlope = 6.0;
// Under this a cut is nothing: it ends at exactly 0 dB rather than decaying
// for ever, and a released band is the unit gain again.
constexpr double kDoneDb = 1e-4;
}  // namespace

void Detector::prepare(const BandMap& map, double average, double floor) {
    map_ = &map;
    average_ = average;
    floor_ = floor;
    env_.assign(map.bands(), 0.0);
    prefix_.assign(map.bands() + 1, 0.0);
    cut_.assign(map.bands(), 0.0);
    gain_.assign(map.bands(), 1.0);
}

void Detector::reset() noexcept {
    std::fill(env_.begin(), env_.end(), 0.0);
    std::fill(prefix_.begin(), prefix_.end(), 0.0);
    std::fill(cut_.begin(), cut_.end(), 0.0);
    std::fill(gain_.begin(), gain_.end(), 1.0);
}

void Detector::sum(std::uint32_t from, std::uint32_t count) noexcept {
    for (std::uint32_t b = from; b < from + count; ++b) prefix_[b + 1] = prefix_[b] + env_[b];
}

double Detector::wanted(std::uint32_t b, const DetectorSettings& s) const noexcept {
    const double f = map_->log2_hz(b);
    const double in_range = dsp::clamp(1.0 - kLimitSlope * (s.log2_low - f), 0.0, 1.0) *
                            dsp::clamp(1.0 - kLimitSlope * (f - s.log2_high), 0.0, 1.0);
    if (in_range <= 0.0) return 0.0;

    const auto last = static_cast<std::int64_t>(map_->bands()) - 1;
    const auto at = static_cast<std::int64_t>(b);
    const double slope = 1.0 / (s.half_width + 1.0);
    const auto reach = static_cast<std::int64_t>(std::ceil(s.half_width));
    double narrow = 0.0, weight = 0.0;
    for (std::int64_t j = -reach; j <= reach; ++j) {
        if (at + j < 0 || at + j > last) continue;
        const double w = 1.0 - static_cast<double>(j < 0 ? -j : j) * slope;
        if (w <= 0.0) continue;
        narrow += w * env_[static_cast<std::size_t>(at + j)];
        weight += w;
    }
    narrow /= weight;
    if (narrow < floor_) return 0.0;

    const std::int64_t guard = reach;
    const auto clip = [last](std::int64_t i) { return std::max<std::int64_t>(0, std::min(i, last)); };
    const std::int64_t in_lo = clip(at - guard), in_hi = clip(at + guard);
    const std::int64_t out_lo = clip(std::min<std::int64_t>(map_->around_first(b), at - guard - kMinAround));
    const std::int64_t out_hi = clip(std::max<std::int64_t>(map_->around_last(b), at + guard + kMinAround));
    const auto total = [this](std::int64_t lo, std::int64_t hi) {
        return prefix_[static_cast<std::size_t>(hi) + 1] - prefix_[static_cast<std::size_t>(lo)];
    };
    const std::int64_t count = (out_hi - out_lo) - (in_hi - in_lo);
    double around = kAroundFloor * narrow;
    if (count > 0) around = std::max(around, (total(out_lo, out_hi) - total(in_lo, in_hi)) / static_cast<double>(count));

    const double over = 10.0 * std::log10(narrow / around) - s.detect_db;
    double cut = 0.0;
    if (over >= 0.5 * kKneeDb) cut = over;
    else if (over > -0.5 * kKneeDb) cut = (over + 0.5 * kKneeDb) * (over + 0.5 * kKneeDb) / (2.0 * kKneeDb);
    return std::min(cut * s.depth, s.max_cut_db) * in_range;
}

void Detector::decide(std::uint32_t b, const DetectorSettings& s) noexcept {
    const double target = wanted(b, s);
    const double a = target > cut_[b] ? s.attack : s.release;
    double cut = a * cut_[b] + (1.0 - a) * target;
    if (target == 0.0 && cut < kDoneDb) cut = 0.0;
    cut_[b] = cut;
    gain_[b] = cut == 0.0 ? 1.0 : dsp::db_to_gain(-cut);
}

}  // namespace sonora::native::resonance
