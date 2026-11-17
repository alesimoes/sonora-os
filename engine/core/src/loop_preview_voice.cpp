// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/loop_preview_voice.h"

namespace sonora {

LoopPreviewVoice::LoopPreviewVoice(std::size_t max_frames) : max_frames_(max_frames) {
    for (int s = 0; s < kSlots; ++s) {
        // Zeroed, so the pages are touched here and not on the first preview.
        slot_data_[s].reset(new float[2 * max_frames_]());
        state_[s].store(kFree, std::memory_order_relaxed);
    }
}

int LoopPreviewVoice::claim() {
    for (int s = 0; s < kSlots; ++s) {
        uint32_t expected = kFree;
        // Acquire: the audio thread's last read of the slot is before its
        // release store of Free, so the caller's writes cannot overtake it.
        if (state_[s].compare_exchange_strong(expected, kLoading, std::memory_order_acquire)) {
            return s;
        }
    }
    return kNoSlot;
}

void LoopPreviewVoice::release(int slot) { state_[slot].store(kFree, std::memory_order_release); }

bool LoopPreviewVoice::play(int slot, std::size_t frames, float gain, uint32_t id) {
    Command c{};
    c.kind = kPlay;
    c.slot = slot;
    c.frames = frames < max_frames_ ? frames : max_frames_;
    c.gain = gain;
    c.id = id;
    // Queued before the command is visible, so the audio thread never sees a
    // Play for a slot still marked Loading.
    state_[slot].store(kQueued, std::memory_order_release);
    if (commands_.write(&c, 1) != 1) {
        release(slot);
        return false;
    }
    return true;
}

bool LoopPreviewVoice::stop(uint32_t why) {
    Command c{};
    c.kind = kStop;
    c.why = why;
    return commands_.write(&c, 1) == 1;
}

void LoopPreviewVoice::post_ended(uint32_t id, uint32_t why) noexcept SONORA_RT {
    Ended e{};
    e.id = id;
    e.why = why;
    if (ended_.write(&e, 1) != 1) lost_ended_.fetch_add(1, std::memory_order_relaxed);
}

void LoopPreviewVoice::free_slot(Cursor& c) noexcept SONORA_RT {
    if (c.slot != kNoSlot) state_[c.slot].store(kFree, std::memory_order_release);
    c = Cursor{};
}

// What plays is said ended now and fades out over kRampFrames; a fade
// already running is cut, which costs at most one ramp's click.
void LoopPreviewVoice::fade_out(uint32_t why) noexcept SONORA_RT {
    if (voice_.slot == kNoSlot) return;
    post_ended(voice_.id, why);
    free_slot(fade_);
    fade_ = voice_;
    fade_.ramp = kRampFrames;
    state_[fade_.slot].store(kFading, std::memory_order_relaxed);
    voice_ = Cursor{};
}

void LoopPreviewVoice::apply(const Command& c) noexcept SONORA_RT {
    if (c.kind == kStop) {
        fade_out(c.why);
        return;
    }
    fade_out(kReplaced);
    voice_.slot = c.slot;
    voice_.pos = 0;
    voice_.frames = c.frames;
    voice_.gain = c.gain;
    voice_.id = c.id;
    voice_.ramp = kRampFrames;
    // Acquire pairs with play()'s release: the samples are visible.
    state_[c.slot].load(std::memory_order_acquire);
    state_[c.slot].store(kPlaying, std::memory_order_relaxed);
}

void LoopPreviewVoice::mix(Cursor& c, bool fading, float* l, float* r,
                           uint32_t n) noexcept SONORA_RT {
    if (c.slot == kNoSlot) return;
    const float* src_l = slot_data_[c.slot].get();
    const float* src_r = src_l + max_frames_;
    const float step = 1.0f / static_cast<float>(kRampFrames);
    uint32_t i = 0;
    for (; i < n && c.pos < c.frames; ++i, ++c.pos) {
        float g = c.gain;
        if (fading) {
            if (c.ramp == 0) break;
            --c.ramp;
            g *= static_cast<float>(c.ramp) * step;
        } else if (c.ramp > 0) {
            g *= static_cast<float>(kRampFrames - c.ramp + 1) * step;
            --c.ramp;
        }
        if (l != nullptr) l[i] += g * src_l[c.pos];
        if (r != nullptr) r[i] += g * src_r[c.pos];
    }
    if (fading ? (c.ramp == 0 || c.pos >= c.frames) : c.pos >= c.frames) {
        if (!fading) post_ended(c.id, kFinished);
        free_slot(c);
    }
}

void LoopPreviewVoice::render(const backend::AudioBlock& block, uint32_t out_l, uint32_t out_r,
                              bool take) noexcept SONORA_RT {
    Command c{};
    while (commands_.read(&c, 1) == 1) apply(c);
    if (take) fade_out(kRecording);
    if (voice_.slot == kNoSlot && fade_.slot == kNoSlot) return;
    float* l = out_l < block.output_count ? block.outputs[out_l] : nullptr;
    float* r = out_r < block.output_count ? block.outputs[out_r] : nullptr;
    mix(fade_, true, l, r, block.nframes);
    mix(voice_, false, l, r, block.nframes);
}

}  // namespace sonora
