// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where a real-time bounce dropped audio (ADR-0306): the audio thread pushes
// (file frame, kind) for a block it could not serve whole, the control thread
// drains it. Fixed storage inside the object, so the audio thread never
// allocates; a full ring drops the mark and counts it, so the total stays
// exact even when a position is lost.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "sonora/rt.h"

namespace sonora {

// The values of api::BounceDropoutKind; core does not include the wire.
enum : uint8_t {
    kDropoutDisk = 0,
    kDropoutDevice = 1,
    kDropoutPlugin = 2,
    kDropoutTap = 3,
    kDropoutLateCallback = 4,
};

class DropoutRing {
public:
    static constexpr uint32_t kCapacity = 256;
    struct Mark {
        uint64_t frame = 0;
        uint8_t kind = 0;
    };

    // Audio thread only.
    void push(uint64_t frame, uint8_t kind) noexcept SONORA_RT {
        const uint32_t w = write_.load(std::memory_order_relaxed);
        if (w - read_.load(std::memory_order_acquire) >= kCapacity) {
            lost_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        marks_[w % kCapacity] = Mark{frame, kind};
        write_.store(w + 1, std::memory_order_release);
    }

    // One consumer thread.
    bool pop(Mark& out) {
        const uint32_t r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false;
        out = marks_[r % kCapacity];
        read_.store(r + 1, std::memory_order_release);
        return true;
    }
    // Marks the full ring dropped; each is still a dropout.
    uint64_t lost() const { return lost_.load(std::memory_order_relaxed); }

private:
    std::array<Mark, kCapacity> marks_{};
    std::atomic<uint32_t> write_{0};
    std::atomic<uint32_t> read_{0};
    std::atomic<uint64_t> lost_{0};
};

}  // namespace sonora
