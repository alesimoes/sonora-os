// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/track_input_stage.h"

#include <algorithm>
#include <cmath>

namespace sonora::dsp {

namespace {

constexpr double kStepDb = 0.05;
constexpr std::int32_t kMaxSteps = 1023;
constexpr std::uint64_t kTrimMask = (std::uint64_t{1} << 11) - 1;
constexpr std::uint64_t kInvert = std::uint64_t{1} << 11;

}  // namespace

std::uint64_t pack_track_input(const TrackInputParams& p) noexcept {
    // Clamped before the cast: NaN or a wild value must not reach a
    // conversion that is undefined for it.
    const double steps = std::isfinite(p.trim_db) ? std::round(p.trim_db / kStepDb) : 0.0;
    const double limit = static_cast<double>(kMaxSteps);
    const auto k = static_cast<std::int32_t>(std::min(limit, std::max(-limit, steps)));
    std::uint64_t field = static_cast<std::uint64_t>(static_cast<std::int64_t>(k)) & kTrimMask;
    if (p.invert) field |= kInvert;
    return field << kTrackInputShift;
}

TrackInputParams unpack_track_input(std::uint64_t word) noexcept SONORA_RT {
    const std::uint64_t field = word >> kTrackInputShift;
    auto k = static_cast<std::int32_t>(field & kTrimMask);
    if (k > kMaxSteps) k -= 2 * (kMaxSteps + 1);
    TrackInputParams p;
    p.trim_db = static_cast<float>(k * kStepDb);
    p.invert = (field & kInvert) != 0;
    return p;
}

TrackInputStage::TrackInputStage(double sample_rate) noexcept { set_sample_rate(sample_rate); }

void TrackInputStage::set_sample_rate(double sample_rate) noexcept {
    rate_ = sample_rate > 0.0 ? sample_rate : 48000.0;
    length_ = static_cast<std::uint32_t>(std::max(1.0, std::round(kFadeSeconds * rate_)));
    snap();
}

void TrackInputStage::set_word(std::uint64_t word) noexcept SONORA_RT {
    const std::uint64_t bits = word >> kTrackInputShift;
    if (bits == bits_) return;
    bits_ = bits;
    const TrackInputParams p = unpack_track_input(word);
    const double gain = p.trim_db == 0.0f ? 1.0 : std::pow(10.0, p.trim_db / 20.0);
    // A target that moves mid-ramp starts a new one from where this one is.
    from_ = goal_ + (from_ - goal_) * left_ / length_;
    goal_ = p.invert ? -gain : gain;
    left_ = length_;
}

void TrackInputStage::snap() noexcept SONORA_RT {
    from_ = goal_;
    left_ = 0;
}

void TrackInputStage::process(float* const* planes, int channels,
                              std::uint32_t n) noexcept SONORA_RT {
    const std::uint32_t ramp = std::min(left_, n);
    const double slope = (from_ - goal_) / length_;
    for (int c = 0; c < channels; ++c) {
        float* x = planes[c];
        for (std::uint32_t i = 0; i < ramp; ++i) {
            x[i] = static_cast<float>(x[i] * (goal_ + slope * (left_ - i - 1)));
        }
        if (goal_ == 1.0) continue;
        for (std::uint32_t i = ramp; i < n; ++i) x[i] = static_cast<float>(x[i] * goal_);
    }
    left_ -= ramp;
    if (left_ == 0) from_ = goal_;
}

}  // namespace sonora::dsp
