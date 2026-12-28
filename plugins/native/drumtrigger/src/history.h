// SPDX-License-Identifier: GPL-3.0-or-later
//
// The recent past of one signal, addressed by frame number: what a decision
// taken a few milliseconds after a hit reads back.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/rt.h"

namespace sonora::native::dt {

class History {
public:
    // Not real-time.
    void prepare(std::size_t frames) {
        std::size_t n = 1;
        while (n < frames) n <<= 1;
        data_.assign(n, 0.0f);
        mask_ = n - 1;
        next_ = 0;
    }
    void reset() noexcept SONORA_RT {
        for (float& v : data_) v = 0.0f;
        next_ = 0;
    }
    // Frames are pushed in order from 0.
    void push(float v) noexcept SONORA_RT { data_[static_cast<std::size_t>(next_++) & mask_] = v; }
    // 0 for a frame before the start, not yet pushed, or already overwritten.
    float at(std::int64_t frame) const noexcept SONORA_RT {
        if (frame < 0 || frame >= next_ || next_ - frame > static_cast<std::int64_t>(data_.size())) return 0.0f;
        return data_[static_cast<std::size_t>(frame) & mask_];
    }

private:
    std::vector<float> data_;
    std::size_t mask_ = 0;
    std::int64_t next_ = 0;
};

}  // namespace sonora::native::dt
