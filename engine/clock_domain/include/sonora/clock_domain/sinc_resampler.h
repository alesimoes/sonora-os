// SPDX-License-Identifier: GPL-3.0-or-later
//
// The follower's resampler (ADR-0289 §2; plan drivers.multi_interface,
// "Resampler quality"): a 32-tap Blackman-windowed sinc read from a table of
// 256 phases, linearly interpolated between phases, with a ratio that may
// change every period. The read position is a 32.32 fixed-point count of
// input frames, so the phase is integrated exactly and the delay through it
// is always known to the frame. At ratio exactly 1 on a whole frame it is a
// copy, bit for bit (the shared-clock case).
//
// Every buffer is sized by the constructor; nothing after it allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/rt.h"

namespace sonora::clock_domain {

class SincResampler {
public:
    static constexpr uint32_t kTaps = 32;
    // Taps before the read position; kTaps - kBefore - 1 after it.
    static constexpr uint32_t kBefore = 15;
    static constexpr uint32_t kPhases = 256;
    static constexpr uint64_t kOne = uint64_t{1} << 32;

    // `max_out`: the most frames one render() asks for. `max_ratio`: the
    // largest step it will be set to (input per output frame).
    SincResampler(uint32_t channels, uint32_t max_out, double max_ratio);

    // Input frames per output frame.
    void set_ratio(double ratio) noexcept SONORA_RT;
    double ratio() const noexcept { return static_cast<double>(step_) / static_cast<double>(kOne); }
    // Rounds the read position to the nearest whole frame; the copy path
    // then holds. Returns the fraction moved, in frames.
    double snap() noexcept SONORA_RT;

    // Input frames to append before render(nframes) can run.
    uint32_t input_needed(uint32_t nframes) const noexcept SONORA_RT;
    // Frames, interleaved by channels(); at most input_needed() of them.
    void append(const float* interleaved, uint32_t frames) noexcept SONORA_RT;
    void append_silence(uint32_t frames) noexcept SONORA_RT;
    // Writes nframes to each out[c]; needs input_needed(nframes) == 0.
    void render(float* const* out, uint32_t nframes) noexcept SONORA_RT;

    // Input frames consumed, read position included: base + fraction.
    uint64_t consumed_whole() const noexcept SONORA_RT { return base_ + (pos_ >> 32); }
    double consumed() const noexcept SONORA_RT;
    // The read position's fraction alone: exact however far the stream ran,
    // where consumed() rounds once the count passes 2^20 frames or so.
    double consumed_fraction() const noexcept SONORA_RT {
        return static_cast<double>(pos_ & (kOne - 1)) / static_cast<double>(kOne);
    }
    // Input frames appended so far.
    uint64_t appended() const noexcept { return base_ + len_; }
    uint32_t channels() const noexcept { return channels_; }

private:
    void build_table();
    float tap(const float* x, uint64_t pos) const noexcept SONORA_RT;
    void compact() noexcept SONORA_RT;

    const uint32_t channels_;
    const std::size_t cap_;          // history frames per channel
    std::vector<float> table_;       // (kPhases + 1) x kTaps
    std::vector<float> hist_;        // channels x cap_
    std::size_t len_ = 0;            // frames held per channel
    uint64_t base_ = 0;              // input frame index of hist_[0]
    uint64_t pos_ = uint64_t{kBefore} << 32;  // read position from hist_[0]
    uint64_t step_ = kOne;
    uint64_t max_step_;
};

}  // namespace sonora::clock_domain
