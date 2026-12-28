// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the sample should sit against the live hit: the lag, within +/-5 ms,
// and the sign at which the first 10 ms of the two correlate best. A
// suggestion only, shown as two meters; nothing moves by itself. The search
// is one lag per audio frame, so it costs the same small amount in every
// block and gives the same figure whatever the block size.
#pragma once

#include <cmath>
#include <cstdint>

#include "history.h"
#include "kit_slot.h"
#include "sonora/rt.h"

namespace sonora::native::dt {

class AlignSuggest {
public:
    static constexpr double kRangeSeconds = 0.005;
    static constexpr double kWindowSeconds = 0.010;

    void prepare(double rate) noexcept {
        range_ = static_cast<std::int64_t>(std::llround(kRangeSeconds * rate));
        window_ = static_cast<std::int64_t>(std::llround(kWindowSeconds * rate));
        lag_step_ = static_cast<std::int64_t>(std::llround(rate / 48000.0));
        if (lag_step_ < 1) lag_step_ = 1;
        sum_step_ = static_cast<std::int64_t>(std::llround(rate / 24000.0));
        if (sum_step_ < 1) sum_step_ = 1;
        reset();
    }
    void reset() noexcept SONORA_RT {
        sample_ = nullptr;
        kit_ = nullptr;
    }
    // Frames of the past the search reads back from the moment it starts.
    std::int64_t span() const noexcept { return 2 * range_ + window_; }

    // `live_at` is the live frame that sample frame 0 lines up with by the
    // anchors; `base` is what the offset would be at a lag of zero, frames.
    void start(const PlayKit* kit, const PlaySample& sample, std::int64_t live_at, double base,
               std::int64_t now) noexcept SONORA_RT {
        kit_ = kit;
        sample_ = &sample;
        live_at_ = live_at;
        base_ = base;
        // Wait until the window at the latest lag has arrived.
        ready_ = live_at + window_ + range_ + 1;
        if (ready_ < now) ready_ = now;
        lag_ = -range_;
        best_ = -1.0;
        prev_ = 0.0;
        have_left_ = false;
        take_right_ = false;
    }

    bool uses(const PlayKit* kit) const noexcept SONORA_RT { return sample_ != nullptr && kit_ == kit; }

    // True on the frame the search ends.
    bool tick(const History& live, std::int64_t now) noexcept SONORA_RT {
        if (sample_ == nullptr || now < ready_) return false;
        double dot = 0.0, energy = 0.0;
        const std::int64_t frames = static_cast<std::int64_t>(sample_->frames);
        for (std::int64_t i = 0; i < window_ && i < frames; i += sum_step_) {
            const double x = live.at(live_at_ + i + lag_);
            dot += x * sample_->mono[static_cast<std::size_t>(i)];
            energy += x * x;
        }
        const double score = energy > 1e-12 ? std::fabs(dot) / std::sqrt(energy) : 0.0;
        if (take_right_) {
            right_ = score;
            take_right_ = false;
        }
        if (score > best_) {
            best_ = score;
            best_lag_ = lag_;
            negative_ = dot < 0.0;
            left_ = prev_;
            right_ = 0.0;
            have_left_ = lag_ > -range_;
            take_right_ = true;
        }
        prev_ = score;
        lag_ += lag_step_;
        if (lag_ <= range_) return false;
        finish();
        return true;
    }

    float offset_ms(double rate) const noexcept SONORA_RT {
        double v = result_ * 1000.0 / rate;
        if (v > 5.0) v = 5.0;
        if (v < -5.0) v = -5.0;
        return static_cast<float>(v);
    }
    bool negative() const noexcept SONORA_RT { return negative_; }

private:
    void finish() noexcept SONORA_RT {
        double lag = static_cast<double>(best_lag_);
        if (have_left_ && !take_right_) {
            const double bend = left_ - 2.0 * best_ + right_;
            if (bend < 0.0) {
                const double shift = 0.5 * (left_ - right_) / bend;
                if (shift >= -0.5 && shift <= 0.5) lag += shift * static_cast<double>(lag_step_);
            }
        }
        result_ = base_ + lag;
        sample_ = nullptr;
    }

    const PlayKit* kit_ = nullptr;
    const PlaySample* sample_ = nullptr;
    std::int64_t range_ = 0, window_ = 0, lag_step_ = 1, sum_step_ = 1;
    std::int64_t live_at_ = 0, ready_ = 0, lag_ = 0, best_lag_ = 0;
    double base_ = 0.0, best_ = 0.0, prev_ = 0.0, left_ = 0.0, right_ = 0.0, result_ = 0.0;
    bool have_left_ = false, take_right_ = false, negative_ = false;
};

}  // namespace sonora::native::dt
