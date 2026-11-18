// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/clock_domain/follower_ring.h"

#include <algorithm>

#include "sonora/clock_domain/follower_output.h"

namespace sonora::clock_domain {

namespace {
// Holes come one or two per xrun; the reader drains them every period.
constexpr std::size_t kEventSlots = 64;
}  // namespace

FollowerRing::FollowerRing(uint32_t channels, uint32_t max_period, uint32_t ring_periods)
    : channels_(std::max<uint32_t>(channels, 1)),
      max_period_(std::max<uint32_t>(max_period, 1)),
      // One frame more: RingBuffer keeps one slot free, and the ring must
      // hold ring_periods whole periods.
      ring_(static_cast<std::size_t>(ring_periods) * max_period_ * channels_ + channels_),
      // RingBuffer rounds up to a power of two; the ring is held to what was
      // asked, so its latency and the centre recentre() aims at are ours.
      capacity_frames_(static_cast<std::size_t>(ring_periods) * max_period_),
      events_(kEventSlots),
      scratch_(static_cast<std::size_t>(max_period_) * channels_, 0.0f),
      zeros_(static_cast<std::size_t>(max_period_) * channels_, 0.0f) {}

void FollowerRing::transfer(const backend::AudioBlock& block) noexcept {
    if (output_ != nullptr) {
        output_->render(block);
    } else {
        // The contract still wants every output frame written.
        for (uint32_t c = 0; c < block.output_count; ++c) {
            if (block.outputs[c] != nullptr) std::fill(block.outputs[c], block.outputs[c] + block.nframes, 0.0f);
        }
    }
    if (started_ && block.frame_time > next_time_) fill_gap(block.frame_time - next_time_);
    // The contract's counter never decreases; one that does is a device
    // restart, and re-seating next_time_ without a word would hide it.
    if (started_ && block.frame_time < next_time_) {
        push_event(-static_cast<int64_t>(next_time_ - block.frame_time), RingEventKind::ClockReset);
    }
    started_ = true;
    next_time_ = block.frame_time + block.nframes;
    if (block.nframes > max_period_) {
        push_event(-static_cast<int64_t>(block.nframes));
        dropped_.fetch_add(block.nframes, std::memory_order_acq_rel);
        overruns_.fetch_add(1, std::memory_order_acq_rel);
        return;
    }
    interleave(block);
    write_frames(scratch_.data(), block.nframes);
}

void FollowerRing::interleave(const backend::AudioBlock& block) noexcept {
    const uint32_t n = block.nframes;
    for (uint32_t c = 0; c < channels_; ++c) {
        const float* in = (c < block.input_count && block.inputs != nullptr) ? block.inputs[c] : nullptr;
        for (uint32_t f = 0; f < n; ++f) scratch_[f * channels_ + c] = in != nullptr ? in[f] : 0.0f;
    }
}

void FollowerRing::write_frames(const float* interleaved, std::size_t frames) noexcept {
    const std::size_t room = room_frames();
    const std::size_t fit = std::min(frames, room);
    if (fit > 0) ring_.write(interleaved, fit * channels_);
    written_ += fit;
    if (fit < frames) {
        push_event(-static_cast<int64_t>(frames - fit));
        dropped_.fetch_add(frames - fit, std::memory_order_acq_rel);
        overruns_.fetch_add(1, std::memory_order_acq_rel);
    }
}

void FollowerRing::fill_gap(uint64_t frames) noexcept {
    push_event(static_cast<int64_t>(frames));
    // Bounded by the ring: whatever does not fit is an overrun, counted
    // without looping over a gap of any length.
    const uint64_t room = room_frames();
    uint64_t left = std::min<uint64_t>(frames, room);
    const uint64_t never = frames - left;
    while (left > 0) {
        const std::size_t chunk = static_cast<std::size_t>(std::min<uint64_t>(left, max_period_));
        write_frames(zeros_.data(), chunk);
        left -= chunk;
    }
    if (never > 0) {
        push_event(-static_cast<int64_t>(never));
        dropped_.fetch_add(never, std::memory_order_acq_rel);
        overruns_.fetch_add(1, std::memory_order_acq_rel);
    }
}

void FollowerRing::push_event(int64_t frames, RingEventKind kind) noexcept {
    const RingEvent e{written_, frames, kind};
    if (events_.write(&e, 1) != 1) lost_events_.fetch_add(1, std::memory_order_acq_rel);
}

std::size_t FollowerRing::room_frames() const noexcept {
    const std::size_t space = ring_.write_space() / channels_;
    const std::size_t held = fill();
    return std::min(space, held >= capacity_frames_ ? 0 : capacity_frames_ - held);
}

std::size_t FollowerRing::read(float* interleaved, std::size_t frames) noexcept {
    const std::size_t n = std::min(frames, fill());
    if (n > 0) ring_.read(interleaved, n * channels_);
    return n;
}

bool FollowerRing::pop_event(RingEvent& event) noexcept {
    return events_.read(&event, 1) == 1;
}

}  // namespace sonora::clock_domain
