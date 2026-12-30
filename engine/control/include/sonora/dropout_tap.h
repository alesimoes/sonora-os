// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio thread's half of the dropout log: after each block it hands the
// backend's own stamp and the block size to a ring. No clock is read here
// (AudioBlock::callback_ns says why) and a full ring only counts.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "sonora/process_callback.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora {

struct BlockStamp {
    uint64_t callback_ns = 0;  // 0: the backend could not tell
    uint32_t nframes = 0;
};

class BlockStampTap final : public backend::ProcessCallback {
public:
    // 2.7 s of 32-frame blocks at 48 kHz; the logger drains every 20 ms.
    static constexpr std::size_t kCapacity = 4096;

    explicit BlockStampTap(backend::ProcessCallback& inner) : inner_(inner), ring_(kCapacity) {}

    void process(const backend::AudioBlock& block) noexcept SONORA_RT override {
        inner_.process(block);
        const BlockStamp s{block.callback_ns, block.nframes};
        if (ring_.write(&s, 1) != 1) untraced_.fetch_add(1, std::memory_order_relaxed);
    }

    // The one consumer thread.
    bool pop(BlockStamp& out) { return ring_.read(&out, 1) == 1; }
    uint64_t untraced() const { return untraced_.load(std::memory_order_relaxed); }

private:
    backend::ProcessCallback& inner_;
    RingBuffer<BlockStamp> ring_;
    std::atomic<uint64_t> untraced_{0};
};

}  // namespace sonora
