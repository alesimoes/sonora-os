// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/balance_tap.h"

#include <algorithm>
#include <cstring>

namespace sonora {

void BalanceTap::prepare(uint32_t sample_rate, uint32_t max_frames, uint32_t tracks,
                         uint32_t buses) {
    max_frames_ = max_frames;
    tracks_ = tracks;
    buses_ = buses;
    // Value-initialised: every page is touched here, not on the audio thread.
    staging_.reset(new float[max_chunk_samples()]());
    silence_.reset(new float[max_frames]());
    slot_of_.reset(new std::atomic<uint8_t>[std::size_t{tracks} + buses]);
    for (std::size_t i = 0; i < std::size_t{tracks} + buses; ++i) {
        slot_of_[i].store(0, std::memory_order_relaxed);
    }
    const auto wanted = static_cast<std::size_t>(kRingSeconds * sample_rate) * kSlots * 2;
    ring_ = std::make_unique<RingBuffer<float>>(
        std::max(wanted, 2 * (max_chunk_samples() + kHeader)));
}

bool BalanceTap::post(const BalanceStrip* strips, uint32_t count, uint32_t table) noexcept {
    if (count >= kSlots) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (entry(strips[i].kind, strips[i].index) == nullptr) return false;
    }
    if (posted_.load(std::memory_order_acquire)) return false;
    std::copy(strips, strips + count, next_.begin());
    next_count_ = count;
    next_table_ = table;
    posted_.store(true, std::memory_order_release);
    return true;
}

std::atomic<uint8_t>* BalanceTap::entry(TapSource kind, uint32_t index) const noexcept SONORA_RT {
    if (kind == TapSource::Track && index < tracks_) return &slot_of_[index];
    if (kind == TapSource::Bus && index < buses_) return &slot_of_[std::size_t{tracks_} + index];
    return nullptr;
}

void BalanceTap::adopt() noexcept SONORA_RT {
    for (uint32_t slot = 1; slot < used_; ++slot) {
        const BalanceStrip& s = current_[slot];
        entry(s.kind, s.index)->store(0, std::memory_order_relaxed);
    }
    for (uint32_t i = 0; i < next_count_; ++i) {
        const BalanceStrip& s = next_[i];
        current_[i + 1] = s;
        entry(s.kind, s.index)->store(static_cast<uint8_t>(i + 1), std::memory_order_relaxed);
    }
    used_ = next_count_ + 1;
    table_ = next_table_;
    breaks_ = true;
    posted_.store(false, std::memory_order_release);
}

void BalanceTap::begin_block(bool measure) noexcept SONORA_RT {
    if (posted_.load(std::memory_order_acquire)) adopt();
    const bool on = measure && enabled_.load(std::memory_order_relaxed);
    if (on == active_.load(std::memory_order_relaxed)) return;
    if (on) breaks_ = true;
    active_.store(on, std::memory_order_relaxed);
}

void BalanceTap::stage(TapSource kind, uint32_t index, const float* const* lr, uint32_t frames,
                       uint64_t stamp) noexcept SONORA_RT {
    uint32_t slot = 0;
    if (kind != TapSource::Master) {
        const std::atomic<uint8_t>* const e = entry(kind, index);
        slot = e != nullptr ? e->load(std::memory_order_relaxed) : 0;
        if (slot == 0) return;
    }
    if (frames > max_frames_) return;
    Slot& s = slots_[slot];
    if (s.held.exchange(true, std::memory_order_acquire)) return;
    std::memcpy(staged(slot, 0), lr[0], frames * sizeof(float));
    std::memcpy(staged(slot, 1), lr[1], frames * sizeof(float));
    s.filled.store(stamp, std::memory_order_relaxed);
    s.held.store(false, std::memory_order_release);
}

void BalanceTap::push(uint32_t frames, uint64_t stamp) noexcept SONORA_RT {
    if (frames == 0 || frames > max_frames_) return;
    // The reader only makes room, so what fits now fits to the last sample.
    if (ring_->write_space() < kHeader + std::size_t{used_} * 2 * frames) {
        dropped_.store(dropped_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        breaks_ = true;
        return;
    }
    Chunk chunk;
    chunk.frames = frames;
    chunk.slots = used_;
    chunk.table = table_;
    chunk.breaks = breaks_ ? 1 : 0;
    breaks_ = false;
    float header[kHeader];
    std::memcpy(header, &chunk, sizeof chunk);
    ring_->write(header, kHeader);
    for (uint32_t slot = 0; slot < used_; ++slot) {
        Slot& s = slots_[slot];
        const bool mine = !s.held.exchange(true, std::memory_order_acquire);
        const bool full = mine && s.filled.load(std::memory_order_relaxed) == stamp;
        for (uint32_t side = 0; side < 2; ++side) {
            ring_->write(full ? staged(slot, side) : silence_.get(), frames);
        }
        if (mine) s.held.store(false, std::memory_order_release);
    }
}

bool BalanceTap::read(Chunk& chunk, float* samples) noexcept {
    if (ring_ == nullptr) return false;
    if (!has_pending_) {
        if (ring_->read_space() < kHeader) return false;
        float header[kHeader];
        ring_->read(header, kHeader);
        std::memcpy(&pending_, header, sizeof pending_);
        has_pending_ = true;
    }
    const std::size_t n = std::size_t{pending_.slots} * 2 * pending_.frames;
    if (ring_->read_space() < n) return false;
    ring_->read(samples, n);
    chunk = pending_;
    has_pending_ = false;
    return true;
}

}  // namespace sonora
