// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/clock_domain/follower_input.h"

#include <algorithm>
#include <cmath>

namespace sonora::clock_domain {

namespace {
constexpr std::size_t kMarkerSlots = 64;

double max_ratio(const ServoConfig& servo) { return 1.0 + (servo.max_ppm + servo.headroom_ppm + 1.0) * 1e-6; }

// Frames of silence the stream starts with. A follower's periods land up
// to one period after its clock completes them, and each master read takes
// a period plus the taps ahead of the read position; half the ring on top
// of both swings the fill between 1.5 and 2.5 periods about half the ring.
uint64_t prefill(const FollowerConfig& c) {
    return static_cast<uint64_t>(c.ring_periods) * c.max_period / 2 + c.max_period + SincResampler::kTaps;
}
}  // namespace

FollowerInput::FollowerInput(const FollowerConfig& config)
    : channels_(std::max<uint32_t>(config.channels, 1)),
      max_period_(std::max<uint32_t>(config.max_period, 1)),
      ring_(channels_, max_period_, std::max<uint32_t>(config.ring_periods, 2)),
      resampler_(channels_, max_period_, max_ratio(config.servo)),
      servo_(config.servo, max_period_),
      markers_(kMarkerSlots),
      fetch_(static_cast<std::size_t>(max_period_) * channels_, 0.0f),
      out_(static_cast<std::size_t>(max_period_) * channels_, 0.0f),
      out_ptr_(channels_, nullptr),
      pending_silence_(prefill(config)),
      latency_(static_cast<uint32_t>(prefill(config)) - SincResampler::kBefore) {
    for (uint32_t c = 0; c < channels_; ++c) out_ptr_[c] = &out_[c * max_period_];
}

void FollowerInput::pull(uint64_t master_frame, uint64_t device_frames, uint32_t nframes) noexcept {
    const uint32_t n = std::min(nframes, max_period_);
    if (gone_) {
        std::fill(out_.begin(), out_.end(), 0.0f);
        return;
    }
    apply_clock_mode();
    period_start_ = resampler_.consumed();
    drain_events(master_frame);
    feed(master_frame, resampler_.input_needed(n));
    resampler_.render(out_ptr_.data(), n);
    recentre(master_frame);
    servo(device_frames);
    state_.store(static_cast<uint32_t>(servo_.state()), std::memory_order_release);
}

void FollowerInput::gone() noexcept {
    gone_ = true;
    servo_.gone();
    std::fill(out_.begin(), out_.end(), 0.0f);
    state_.store(static_cast<uint32_t>(LockState::Gone), std::memory_order_release);
}

void FollowerInput::apply_clock_mode() noexcept {
    const bool shared = shared_.load(std::memory_order_acquire);
    if (shared == pinned_) return;
    pinned_ = shared;
    if (shared) {
        resampler_.set_ratio(1.0);
        resampler_.snap();
        servo_.pin();
    } else {
        servo_.release();
    }
    ratio_.store(servo_.ratio(), std::memory_order_release);
}

void FollowerInput::drain_events(uint64_t master_frame) noexcept {
    RingEvent e{};
    while (ring_.pop_event(e)) {
        // Ring frame k reaches the stream after the silence fed and owed,
        // less the ring frames recentre() threw away.
        const uint64_t at = silence_ + pending_silence_ + e.ring_index - removed_;
        mark(to_master(master_frame, at), e.frames,
             e.frames > 0 ? DiscontinuityCause::DeviceGap : DiscontinuityCause::RingOverrun);
    }
}

void FollowerInput::feed(uint64_t master_frame, uint32_t frames) noexcept {
    uint32_t need = frames;
    const uint32_t owed = static_cast<uint32_t>(std::min<uint64_t>(pending_silence_, need));
    resampler_.append_silence(owed);
    pending_silence_ -= owed;
    silence_ += owed;
    need -= owed;
    const std::size_t chunk = fetch_.size() / channels_;
    while (need > 0) {
        const std::size_t got = ring_.read(fetch_.data(), std::min<std::size_t>(need, chunk));
        if (got == 0) break;
        resampler_.append(fetch_.data(), static_cast<uint32_t>(got));
        ring_read_ += got;
        need -= static_cast<uint32_t>(got);
    }
    if (need == 0) return;
    const uint64_t at = resampler_.appended();
    resampler_.append_silence(need);
    silence_ += need;
    underruns_.fetch_add(1, std::memory_order_acq_rel);
    mark(to_master(master_frame, at), need, DiscontinuityCause::RingUnderrun);
}

void FollowerInput::recentre(uint64_t master_frame) noexcept {
    // After a read the fill swings between one and two periods; past two and
    // a half, the follower's next periods (two may land at once) would not
    // fit. It goes back to its mean, so a burst of late periods costs one
    // marked jump instead of an overrun every period.
    const std::size_t cap = ring_.capacity_frames();
    const std::size_t fill = ring_.fill();
    if (fill + max_period_ + max_period_ / 2 <= cap) return;
    const std::size_t centre = cap / 2 - max_period_ / 2;
    std::size_t drop = fill - centre;
    const uint64_t at = silence_ + pending_silence_ + ring_read_ - removed_;
    const std::size_t chunk = fetch_.size() / channels_;
    std::size_t dropped = 0;
    while (drop > 0) {
        const std::size_t got = ring_.read(fetch_.data(), std::min(drop, chunk));
        if (got == 0) break;
        dropped += got;
        drop -= got;
    }
    ring_read_ += dropped;
    removed_ += dropped;
    mark(to_master(master_frame, at), -static_cast<int64_t>(dropped), DiscontinuityCause::Recentre);
}

void FollowerInput::servo(uint64_t device_frames) noexcept {
    // The follower's frames less the stream frames the resampler consumed:
    // a pure rate error. Silence the master inserts and frames it drops move
    // the stream and the clock apart by a marked, exact amount, and the
    // servo must not take that back silently, so neither term appears.
    // Both ends at the period's start: DeviceSet::frames() is the clock as
    // the period began. kBefore: the resampler starts that far in.
    const double error = static_cast<double>(device_frames) + SincResampler::kBefore - period_start_;
    error_.store(error, std::memory_order_release);
    if (pinned_) return;
    resampler_.set_ratio(servo_.update(error));
    ratio_.store(servo_.ratio(), std::memory_order_release);
}

uint64_t FollowerInput::to_master(uint64_t master_frame, uint64_t stream_index) const noexcept {
    const double ahead = (static_cast<double>(stream_index) - period_start_) / resampler_.ratio();
    const double at = static_cast<double>(master_frame) + ahead;
    return at <= 0.0 ? 0 : static_cast<uint64_t>(std::llround(at));
}

void FollowerInput::mark(uint64_t master_frame, int64_t frames, DiscontinuityCause cause) noexcept {
    const Discontinuity d{master_frame, frames, cause};
    if (markers_.write(&d, 1) != 1) lost_markers_.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace sonora::clock_domain
