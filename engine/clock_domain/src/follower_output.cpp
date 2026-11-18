// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/clock_domain/follower_output.h"

#include <algorithm>
#include <cmath>

#include "sonora/clock_domain/follower_input.h"
#include "sonora/dsp/denormals.h"

namespace sonora::clock_domain {

namespace {
// The input servo already follows the drift; this term only holds the
// ring's mean where it settled. 1e-6 per frame of error, at 256-frame
// periods, is a time constant of about 4 000 periods: far below what an ear
// hears as pitch, far above the mean's 64-period smoothing, so the loop
// cannot ring.
constexpr double kTrimPerFrame = 1e-6;
constexpr double kMaxTrim = 100e-6;
constexpr double kMeanWeight = 1.0 / 64.0;
// Input ratio bound (servo) plus the trim, with room to spare.
constexpr double kMaxRatio = 1.01;
// Renders after the input locks before the output's centre is taken: the
// servo's last corrections and the mean's smoothing are over by then.
constexpr uint32_t kSettlePeriods = 1024;

// Same as FollowerInput's: the two directions carry one latency.
uint64_t prefill_of(const FollowerOutputConfig& c) {
    return static_cast<uint64_t>(c.ring_periods) * c.max_period / 2 + c.max_period + SincResampler::kTaps;
}
}  // namespace

FollowerOutput::FollowerOutput(const FollowerOutputConfig& config, const FollowerInput& clock)
    : clock_(clock),
      channels_(std::max<uint32_t>(config.channels, 1)),
      max_period_(std::max<uint32_t>(config.max_period, 1)),
      prefill_(prefill_of({channels_, max_period_, std::max<uint32_t>(config.ring_periods, 2)})),
      latency_(static_cast<uint32_t>(prefill_) - SincResampler::kBefore),
      ring_((prefill_ + static_cast<uint64_t>(std::max<uint32_t>(config.ring_periods, 2)) * max_period_ / 2 +
             max_period_) * channels_ + channels_),
      capacity_frames_(static_cast<std::size_t>(prefill_ +
                                                static_cast<uint64_t>(std::max<uint32_t>(config.ring_periods, 2)) *
                                                    max_period_ / 2 +
                                                max_period_)),
      resampler_(channels_, max_period_, kMaxRatio),
      push_scratch_(static_cast<std::size_t>(max_period_) * channels_, 0.0f),
      fetch_(static_cast<std::size_t>(max_period_) * channels_, 0.0f),
      out_(static_cast<std::size_t>(max_period_) * channels_, 0.0f),
      out_ptr_(channels_, nullptr),
      pushed_(prefill_) {
    for (uint32_t c = 0; c < channels_; ++c) out_ptr_[c] = &out_[static_cast<std::size_t>(c) * max_period_];
    // The prefill is the ring's centre, written before any thread can read.
    for (uint64_t left = prefill_; left > 0;) {
        const std::size_t chunk = static_cast<std::size_t>(std::min<uint64_t>(left, max_period_));
        ring_.write(push_scratch_.data(), chunk * channels_);
        left -= chunk;
    }
}

void FollowerOutput::push(const float* const* planes, uint32_t count, uint32_t nframes) noexcept {
    if (nframes > max_period_) {
        overruns_.fetch_add(1, std::memory_order_acq_rel);
        return;
    }
    for (uint32_t c = 0; c < channels_; ++c) {
        const float* in = (planes != nullptr && c < count) ? planes[c] : nullptr;
        for (uint32_t f = 0; f < nframes; ++f) push_scratch_[f * channels_ + c] = in != nullptr ? in[f] : 0.0f;
    }
    const std::size_t held = fill();
    const std::size_t room =
        std::min(ring_.write_space() / channels_, held >= capacity_frames_ ? 0 : capacity_frames_ - held);
    const std::size_t fit = std::min<std::size_t>(nframes, room);
    if (fit > 0) ring_.write(push_scratch_.data(), fit * channels_);
    pushed_.fetch_add(fit, std::memory_order_acq_rel);
    if (fit < nframes) overruns_.fetch_add(1, std::memory_order_acq_rel);
}

void FollowerOutput::steer() noexcept {
    const LockState state = clock_.lock_state();
    const bool pin = state == LockState::Pinned;
    if (pin && !pinned_) {
        resampler_.set_ratio(1.0);
        resampler_.snap();
    }
    pinned_ = pin;
    if (pinned_) {
        ratio_.store(1.0, std::memory_order_release);
        return;
    }
    const double in = clock_.ratio();
    const double base = in > 0.0 ? 1.0 / in : 1.0;
    const double trim =
        centred_ ? std::clamp((mean_error_ - centre_) * kTrimPerFrame, -kMaxTrim, kMaxTrim) : 0.0;
    const double r = base * (1.0 + trim);
    resampler_.set_ratio(r);
    ratio_.store(r, std::memory_order_release);
}

void FollowerOutput::measure() noexcept {
    const uint64_t stream = pushed_.load(std::memory_order_acquire) + inserted_ - dropped_;
    const double outstanding =
        static_cast<double>(static_cast<int64_t>(stream - resampler_.consumed_whole())) -
        resampler_.consumed_fraction();
    const double error = outstanding - static_cast<double>(latency_);
    mean_error_ += (error - mean_error_) * kMeanWeight;
    // Where the two callbacks fall against each other puts the mean anywhere
    // within a period of the prefill; that offset is held from lock on, so
    // the trim keeps the delay where it settled instead of walking it.
    const LockState state = clock_.lock_state();
    if (!centred_ && (state == LockState::Locked || state == LockState::Pinned) &&
        ++settling_ >= kSettlePeriods) {
        centre_ = mean_error_;
        centred_ = true;
    }
    const double off = mean_error_ - (centred_ ? centre_ : 0.0);
    if (std::fabs(off) > 2.0 * static_cast<double>(max_period_)) {
        recentre(off);
        mean_error_ -= off;
    }
}

void FollowerOutput::recentre(double error) noexcept {
    recentres_.fetch_add(1, std::memory_order_acq_rel);
    const auto frames = static_cast<uint64_t>(std::llround(std::fabs(error)));
    if (error < 0.0) {
        // Owed to the stream: feed() plays it before the ring's next frame.
        inserted_ += frames;
        owed_ += frames;
        return;
    }
    uint64_t left = std::min<uint64_t>(frames, fill());
    while (left > 0) {
        const std::size_t chunk = static_cast<std::size_t>(std::min<uint64_t>(left, max_period_));
        const std::size_t got = ring_.read(fetch_.data(), chunk * channels_) / channels_;
        dropped_ += got;
        if (got == 0) break;
        left -= got;
    }
}

void FollowerOutput::feed(uint32_t frames) noexcept {
    bool short_ring = false;
    while (frames > 0) {
        if (owed_ > 0) {
            const uint32_t c = static_cast<uint32_t>(std::min<uint64_t>({frames, owed_, max_period_}));
            resampler_.append_silence(c);
            owed_ -= c;
            frames -= c;
            continue;
        }
        const uint32_t chunk = std::min(frames, max_period_);
        const std::size_t want = std::min<std::size_t>(chunk, fill());
        const std::size_t got = want > 0 ? ring_.read(fetch_.data(), want * channels_) / channels_ : 0;
        if (got > 0) resampler_.append(fetch_.data(), static_cast<uint32_t>(got));
        if (got < chunk) {
            resampler_.append_silence(chunk - static_cast<uint32_t>(got));
            inserted_ += chunk - got;
            short_ring = true;
        }
        frames -= chunk;
    }
    if (short_ring) underruns_.fetch_add(1, std::memory_order_acq_rel);
}

void FollowerOutput::render(const backend::AudioBlock& block) noexcept {
    const uint32_t n = block.nframes;
    if (n > max_period_) {
        for (uint32_t c = 0; c < block.output_count; ++c) {
            if (block.outputs[c] != nullptr) std::fill(block.outputs[c], block.outputs[c] + n, 0.0f);
        }
        oversize_.fetch_add(1, std::memory_order_acq_rel);
        return;
    }
    const dsp::DenormalGuard guard;
    steer();
    feed(resampler_.input_needed(n));
    resampler_.render(out_ptr_.data(), n);
    measure();
    for (uint32_t c = 0; c < block.output_count; ++c) {
        float* out = block.outputs[c];
        if (out == nullptr) continue;
        if (c < channels_) {
            std::copy(out_ptr_[c], out_ptr_[c] + n, out);
        } else {
            std::fill(out, out + n, 0.0f);
        }
    }
}

}  // namespace sonora::clock_domain
