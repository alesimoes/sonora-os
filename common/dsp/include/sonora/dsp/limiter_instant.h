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
//
// Hold (set_hold, 0 by default): the release starts only that long after the
// last peak that needed the gain. Without it the gain recovers between the two
// peaks of every cycle of a low tone and is pulled down again by the next, which
// is distortion: 3 % on a 100 Hz tone at a release of 50 ms, 13 % at 5 ms
// (measured on the plug-in). Held over a half cycle it is a constant.
//
// True peak (set_true_peak, off by default): the detector of limiter.h listens
// too. It finds a peak between the samples half its length late, so the first
// one passes; the gain it asks for is then held, and the rest of a sustained
// sound is under the ceiling between the samples as well. Not a guarantee: that
// takes the look-ahead.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sonora/dsp/limiter.h"
#include "sonora/dsp/true_peak.h"
#include "sonora/rt.h"

namespace sonora::dsp {

class InstantLimiter {
public:
    static constexpr std::uint32_t kMaxChannels = LookaheadLimiter::kMaxChannels;

    // Allocates (the true-peak detector's history).
    void prepare(double sample_rate, std::uint32_t channels) {
        rate_ = sample_rate;
        channels_ = std::min(channels, kMaxChannels);
        tp_.prepare(channels_, kDetectorTaps, 80.0, true);
        set_release(0.05);
        reset();
    }
    void reset() noexcept {
        for (double& g : gain_) g = 1.0;
        for (std::uint32_t& h : left_) h = 0;
        tp_.reset();
        min_gain_seen_ = 1.0;
    }
    static constexpr std::uint32_t latency() noexcept { return 0; }

    void set_ceiling(double linear) noexcept { ceiling_ = linear; }
    void set_release(double seconds) noexcept {
        release_coeff_ = std::exp(-1.0 / (std::fmax(seconds, 1e-4) * rate_));
    }
    void set_hold(double seconds) noexcept {
        hold_ = static_cast<std::uint32_t>(std::fmax(seconds, 0.0) * rate_);
    }
    void set_true_peak(bool on) noexcept { true_peak_ = on; }
    void set_linked(bool on) noexcept { linked_ = on; }

    // In place, one frame.
    void process_frame(float* frame) noexcept SONORA_RT {
        double peak_all = 0.0;
        double peaks[kMaxChannels];
        for (std::uint32_t c = 0; c < channels_; ++c) {
            peaks[c] = std::fabs(static_cast<double>(frame[c]));
            // Aimed a little under the ceiling, as the look-ahead limiter does.
            if (true_peak_) peaks[c] = std::fmax(peaks[c], tp_.process(c, frame[c]) / LookaheadLimiter::kSafetyGain);
            peak_all = std::fmax(peak_all, peaks[c]);
        }
        for (std::uint32_t c = 0; c < channels_; ++c) {
            const double peak = linked_ ? peak_all : peaks[c];
            const double need = peak > ceiling_ ? ceiling_ / peak : 1.0;
            if (hold_ != 0 && need < 1.0 && need <= gain_[c] * kSamePeak) left_[c] = hold_;
            if (left_[c] != 0) {
                --left_[c];
                gain_[c] = std::fmin(need, gain_[c]);
            } else {
                const double released = 1.0 - (1.0 - gain_[c]) * release_coeff_;
                gain_[c] = std::fmin(need, released);
            }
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
    static constexpr std::uint32_t kDetectorTaps = 32;
    // A peak that needs within 0.17 dB of the present gain is the same tone's
    // next one, not the start of a release.
    static constexpr double kSamePeak = 1.02;
    double rate_ = 48000.0;
    std::uint32_t channels_ = 0;
    double ceiling_ = 1.0;
    double release_coeff_ = 0.0;
    bool linked_ = true;
    bool true_peak_ = false;
    std::uint32_t hold_ = 0;
    std::uint32_t left_[kMaxChannels] = {};
    TruePeakDetector tp_;
    double gain_[kMaxChannels] = {};
    double min_gain_seen_ = 1.0;
};

}  // namespace sonora::dsp
