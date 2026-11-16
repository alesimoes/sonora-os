// SPDX-License-Identifier: GPL-3.0-or-later
//
// A peak limiter with no look-ahead, and so no latency: the zero-latency
// way to hold a ceiling (the native limiter's default, ADR-0011 §1.5 on
// PDC; the look-ahead limiter of limiter.h stays as the explicit
// "look-ahead" mode).
//
// Gain computer: the gain drops at once to ceiling / peak when the current
// sample would pass the ceiling (attack = 0, the only attack that needs no
// future), and recovers toward unity along a one-pole release. A step in
// gain is a click on a hard peak, which a look-ahead ramp avoids; that is
// the price of zero delay, and why the look-ahead mode exists. The last
// stage clamps each output sample to the ceiling, so the ceiling holds in
// sample-peak terms without exception. It is a sample-peak guarantee, not a
// true-peak one: a true-peak guard needs an oversampler and so latency
// (limiter.h, TruePeakGuard).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sonora/dsp/limiter.h"
#include "sonora/rt.h"

namespace sonora::dsp {

class InstantLimiter {
public:
    static constexpr std::uint32_t kMaxChannels = LookaheadLimiter::kMaxChannels;

    void prepare(double sample_rate, std::uint32_t channels) noexcept {
        rate_ = sample_rate;
        channels_ = std::min(channels, kMaxChannels);
        set_release(0.05);
        reset();
    }
    void reset() noexcept {
        for (double& g : gain_) g = 1.0;
        min_gain_seen_ = 1.0;
    }
    static constexpr std::uint32_t latency() noexcept { return 0; }

    void set_ceiling(double linear) noexcept { ceiling_ = linear; }
    void set_release(double seconds) noexcept {
        release_coeff_ = std::exp(-1.0 / (std::fmax(seconds, 1e-4) * rate_));
    }
    void set_linked(bool on) noexcept { linked_ = on; }

    // In place, one frame.
    void process_frame(float* frame) noexcept SONORA_RT {
        double peak_all = 0.0;
        for (std::uint32_t c = 0; c < channels_; ++c) {
            peak_all = std::fmax(peak_all, std::fabs(static_cast<double>(frame[c])));
        }
        for (std::uint32_t c = 0; c < channels_; ++c) {
            const double peak = linked_ ? peak_all : std::fabs(static_cast<double>(frame[c]));
            const double need = peak > ceiling_ ? ceiling_ / peak : 1.0;
            const double released = 1.0 - (1.0 - gain_[c]) * release_coeff_;
            gain_[c] = std::fmin(need, released);
            min_gain_seen_ = std::fmin(min_gain_seen_, gain_[c]);
            const double y = static_cast<double>(frame[c]) * gain_[c];
            frame[c] = static_cast<float>(std::fmax(-ceiling_, std::fmin(ceiling_, y)));
        }
    }

    // Deepest gain reduction since the last call, in dB (<= 0).
    double take_gain_reduction_db() noexcept {
        const double db = 20.0 * std::log10(std::fmax(min_gain_seen_, 1e-9));
        min_gain_seen_ = 1.0;
        return db;
    }

private:
    double rate_ = 48000.0;
    std::uint32_t channels_ = 0;
    double ceiling_ = 1.0;
    double release_coeff_ = 0.0;
    bool linked_ = true;
    double gain_[kMaxChannels] = {};
    double min_gain_seen_ = 1.0;
};

}  // namespace sonora::dsp
