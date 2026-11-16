// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/loop_preview/preview_voice.h"

#include <algorithm>

namespace sonora::loop_preview {
namespace {

// The mailbox word: kind in bits 0..7, slot in 8..15, preview id in 32..63.
// Zero is "nothing posted", which the audio thread leaves behind.
enum Kind : std::uint64_t { kNone = 0, kStart = 1, kEnd = 2 };

constexpr std::uint64_t encode(std::uint64_t kind, std::uint64_t slot_or_why, std::uint32_t id) {
    return kind | (slot_or_why << 8) | (static_cast<std::uint64_t>(id) << 32);
}
constexpr std::uint64_t kind_of(std::uint64_t w) { return w & 0xff; }
constexpr std::uint32_t field_of(std::uint64_t w) {
    return static_cast<std::uint32_t>((w >> 8) & 0xff);
}
constexpr std::uint32_t id_of(std::uint64_t w) { return static_cast<std::uint32_t>(w >> 32); }

// Ends per period are at most three (replaced, recording, finished); 16
// leaves the control thread many turns of slack.
constexpr std::size_t kEndRing = 16;

}  // namespace

PreviewVoice::PreviewVoice(std::uint32_t sample_rate, std::uint32_t max_seconds)
    : sample_rate_(sample_rate),
      capacity_(static_cast<std::int64_t>(sample_rate) * max_seconds),
      ends_(kEndRing) {
    // value-initialised, so every page is touched now and none faults in
    // the callback
    for (Slot& s : slots_) {
        for (auto& ch : s.data) ch.assign(static_cast<std::size_t>(capacity_), 0.0f);
    }
}

int PreviewVoice::writable_slot(std::uint32_t& withdrawn) {
    withdrawn = 0;
    const std::uint64_t old = mailbox_.exchange(0, std::memory_order_acq_rel);
    if (kind_of(old) == kStart) {
        // Not taken: the audio thread still holds what it held.
        withdrawn = id_of(old);
    } else {
        // Every start posted so far was taken, the last one included.
        held_ = last_posted_;
    }
    return held_ < 0 ? 0 : 1 - held_;
}

void PreviewVoice::post_start(int slot, std::int64_t frames, float gain, std::uint32_t id) {
    slots_[slot].frames = std::min(frames, capacity_);
    slots_[slot].gain = gain;
    mailbox_.store(encode(kStart, static_cast<std::uint64_t>(slot), id),
                   std::memory_order_release);
    last_posted_ = slot;
}

std::uint32_t PreviewVoice::post_end(api::LoopPreviewEnd why) {
    const std::uint64_t old =
        mailbox_.exchange(encode(kEnd, static_cast<std::uint64_t>(why), 0),
                          std::memory_order_acq_rel);
    if (kind_of(old) == kStart) return id_of(old);
    held_ = last_posted_;
    return 0;
}

void PreviewVoice::finish(api::LoopPreviewEnd why) noexcept {
    if (active_ < 0) return;
    const VoiceEnd e{active_id_, static_cast<std::uint32_t>(why)};
    if (ends_.write(&e, 1) != 1) overruns_.fetch_add(1, std::memory_order_relaxed);
    active_ = -1;
    active_id_ = 0;
    cursor_ = 0;
    sounding_.store(false, std::memory_order_relaxed);
}

void PreviewVoice::process(float* left, float* right, std::uint32_t frames,
                           bool recording) noexcept {
    if (mailbox_.load(std::memory_order_relaxed) != 0) {
        const std::uint64_t m = mailbox_.exchange(0, std::memory_order_acq_rel);
        if (kind_of(m) == kStart) {
            finish(api::LoopPreviewEnd::Replaced);
            active_ = static_cast<int>(field_of(m));
            active_id_ = id_of(m);
            cursor_ = 0;
            sounding_.store(true, std::memory_order_relaxed);
        } else if (kind_of(m) == kEnd) {
            finish(static_cast<api::LoopPreviewEnd>(field_of(m)));
        }
    }
    if (active_ < 0) return;
    if (recording) {
        finish(api::LoopPreviewEnd::Recording);
        return;
    }
    const Slot& s = slots_[active_];
    const std::int64_t n = std::min<std::int64_t>(frames, s.frames - cursor_);
    const float* l = s.data[0].data() + cursor_;
    const float* r = s.data[1].data() + cursor_;
    for (std::int64_t i = 0; i < n; ++i) {
        left[i] += l[i] * s.gain;
        right[i] += r[i] * s.gain;
    }
    cursor_ += n;
    if (cursor_ >= s.frames) finish(api::LoopPreviewEnd::Finished);
}

}  // namespace sonora::loop_preview
