// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a take records: each armed track's window opened, written and closed in
// band on its capture ring (timeline-model.md, "Closing a take while
// rolling"). Audio thread only.
#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "sonora/disk_thread.h"
#include "sonora/session.h"
#include "sonora/track.h"

namespace sonora {

namespace {

float block_peak(const float* in, uint32_t frames) noexcept SONORA_RT {
    float peak = 0.0f;
    for (uint32_t f = 0; in != nullptr && f < frames; ++f) {
        const float a = in[f] < 0.0f ? -in[f] : in[f];
        if (a > peak) peak = a;
    }
    return peak;
}

}  // namespace

void Session::meter_inputs(const PlaybackPlan& plan,
                           const backend::AudioBlock& block) noexcept SONORA_RT {
    const std::size_t metered = std::min<std::size_t>(tracks_.size(), live_tracks());
    for (std::size_t i = 0; i < metered; ++i) {
        const TrackMixView v = mix_view(plan, i);
        const float* const left = input_of(block, v.input);
        const float* const right =
            v.capture_width >= 2 ? input_of(block, v.input_right) : nullptr;
        if (left == nullptr && right == nullptr) continue;
        tracks_[i]->report_peak(
            std::max(block_peak(left, block.nframes), block_peak(right, block.nframes)));
    }
}

void Session::write_capture(std::size_t i, const backend::AudioBlock& block, uint32_t first,
                            uint32_t count) noexcept SONORA_RT {
    Track& t = *tracks_[i];
    RingBuffer<float>& ring = t.capture_ring();
    const float* const left = input_of(block, t.input());
    if (window_width_[i] < 2) {
        if (left == nullptr) return;
        const std::size_t wrote = ring.write(left + first, count);
        captured_[i] += wrote;
        if (wrote < count) t.note_overrun();
        return;
    }
    const float* const right = input_of(block, t.input_right());
    if (left == nullptr && right == nullptr) return;
    // Half a frame in the ring would swap the sides of everything after it.
    const std::size_t room = ring.write_space() / 2;
    const auto fits = static_cast<uint32_t>(std::min<std::size_t>(room, count));
    if (fits < count) t.note_overrun();
    constexpr uint32_t kChunk = 128;
    float frames[2 * kChunk];
    for (uint32_t done = 0; done < fits;) {
        const uint32_t n = std::min(kChunk, fits - done);
        for (uint32_t f = 0; f < n; ++f) {
            frames[2 * f] = left != nullptr ? left[first + done + f] : 0.0f;
            frames[2 * f + 1] = right != nullptr ? right[first + done + f] : 0.0f;
        }
        captured_[i] += ring.write(frames, 2 * static_cast<std::size_t>(n));
        done += n;
    }
}

void Session::capture(const backend::AudioBlock& block, bool recording, uint32_t take,
                      uint32_t start, uint64_t playhead, bool first) noexcept SONORA_RT {
    const uint32_t nframes = block.nframes;
    // The frames of this block the take records: its range, cut to the
    // block. Empty before the range and after it.
    const uint64_t end = playhead + nframes;
    const uint64_t from = capture_from_ > playhead ? capture_from_ : playhead;
    const uint64_t to = capture_to_ < end ? capture_to_ : end;
    const bool in_range = recording && from < to;
    // Started too late to record anything (the files open after
    // start_punch() checked the playhead, and the transport rolls on).
    // Without a window no close record would ever reach these files, which
    // stop() alone would then close.
    const bool passed = first && playhead >= capture_to_;
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        Track& t = *tracks_[i];
        uint32_t& window = window_take_[i];
        const bool wanted = in_range && t.rec_armed() && (!take_punched_ || t.in_punch_take());
        CaptureBoundary b{};
        b.track = static_cast<uint32_t>(i);
        // Timeline frames are the playhead's less the take's L (ADR-0019 §2).
        b.timeline = playhead > take_latency_ ? playhead - take_latency_ : 0;
        // A take started over another closes it and opens itself on the
        // same sample: nothing lost or repeated between the two files.
        if (window != kNoWindow && (!wanted || window != take)) {
            b.kind = CaptureBoundary::Kind::Close;
            b.take = window;
            b.start = window_start_[i];
            b.at = captured_[i];
            // Lost, the file ends where the next window opens, or at stop().
            if (boundaries_->write(&b, 1) != 1) {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
            }
            window = kNoWindow;
        }
        if (passed && t.rec_armed() && (!take_punched_ || t.in_punch_take())) {
            b.kind = CaptureBoundary::Kind::Open;
            b.take = take;
            b.start = start;
            b.at = captured_[i];
            if (boundaries_->write(&b, 1) == 1) {
                b.kind = CaptureBoundary::Kind::Close;
                if (boundaries_->write(&b, 1) != 1) {
                    boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
                }
            } else {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
                t.note_overrun();
            }
            continue;
        }
        if (wanted && window == kNoWindow) {
            b.kind = CaptureBoundary::Kind::Open;
            b.take = take;
            b.start = start;
            b.at = captured_[i];
            b.timeline = from - take_latency_;
            // A late open, after a loop take's first wraps, numbers its file's
            // passes from the take's count, not from 1. This block's own
            // wraps follow the open.
            b.ordinal = loop_wrap_count_;
            if (boundaries_->write(&b, 1) == 1) {
                window = take;
                window_start_[i] = start;
                window_width_[i] = t.take_width();
            } else {
                // Tried again next block: the take starts late on this track.
                // If it ends first (punch_out(), a take over it, its range),
                // there is no retry: the slot opened for it stays held, its
                // file empty, and closed_takes() holds the take back, until
                // this track's next open or stop() closes it.
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
                t.note_overrun();
            }
        }
        if (window == kNoWindow) continue;

        // Capture is pre-fader by design: the fader is a monitoring decision
        // and must not be baked into the recorded file.
        const uint64_t block_start = captured_[i];
        write_capture(i, block, static_cast<uint32_t>(from - playhead),
                      static_cast<uint32_t>(to - from));
        // After the samples before it, as an Open or a Close is. A loop
        // take captures its whole block, so the sample at the wrap's offset
        // is block_start plus that offset; the one that lines up with A
        // arrives `latency` samples later (ADR-0016 C7).
        for (uint32_t k = 0; k < block_wraps_ && window == take; ++k) {
            b.kind = CaptureBoundary::Kind::Wrap;
            b.take = window;
            b.start = window_start_[i];
            b.ordinal = loop_wrap_count_ + 1 + k;
            b.at = block_start +
                   window_width_[i] * (block_wrap_offset_ +
                                       static_cast<uint64_t>(k) * (loop_to_ - loop_from_) +
                                       punch_->latency);
            b.timeline = loop_from_;
            // Lost, its place in the take's wrap list stays empty, and
            // engine/control places that pass by loop length (ADR-0016 §5).
            if (boundaries_->write(&b, 1) != 1) {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
            }
        }
        // The out point: the file closes at its frame, in band, and the
        // transport rolls on.
        if (to == capture_to_) {
            b.kind = CaptureBoundary::Kind::Close;
            b.take = window;
            b.start = window_start_[i];
            b.at = captured_[i];
            b.timeline = to - take_latency_;
            if (boundaries_->write(&b, 1) != 1) {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
            }
            window = kNoWindow;
        }
    }
}

}  // namespace sonora
