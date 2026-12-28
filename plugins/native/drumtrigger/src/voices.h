// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one-shot players. A voice starts at a fractional output frame, so a
// sample's anchor lands on the hit's anchor exactly and not to the nearest
// sample. Four voices; a new hit fades the older ones out in 12 ms.
#pragma once

#include <cstdint>

#include "kit_slot.h"
#include "sonora/rt.h"

namespace sonora::native::dt {

class Voices {
public:
    static constexpr int kCount = 4;

    // Not real-time.
    void prepare(double rate) noexcept;
    void reset() noexcept SONORA_RT;

    // The sample's frame 0 belongs at output frame `start`; `now` is the
    // frame being rendered. A start already past skips into the sample with
    // a short fade in. `length` is where the tail is faded out, in frames.
    void start(const PlayKit* kit, const PlaySample& sample, double start, float gain, std::int64_t length,
               std::int64_t now) noexcept SONORA_RT;

    // Adds frame `n` of every voice to out[0] and out[1].
    void render(std::int64_t n, float out[2]) noexcept SONORA_RT;

    bool uses(const PlayKit* kit) const noexcept SONORA_RT {
        for (const Voice& v : voices_) {
            if (v.sample != nullptr && v.kit == kit) return true;
        }
        return false;
    }

private:
    static constexpr int kTaps = 16;

    struct Voice {
        const PlayKit* kit = nullptr;
        const PlaySample* sample = nullptr;  // null: free
        std::int64_t first = 0;    // output frame of sample position `frac`
        std::int64_t audible = 0;  // the first frame it sounds
        std::int64_t fade_from = 0;
        std::int64_t end = 0;      // sample position where it stops
        std::uint64_t order = 0;
        float taps[kTaps] = {};
        bool whole = true;  // no fraction: read the sample as it is
        bool late = false;
        float gain = 0.0f;
    };

    static void set_fraction(Voice& v, double frac) noexcept SONORA_RT;

    Voice voices_[kCount];
    std::uint64_t started_ = 0;
    std::int64_t fade_frames_ = 1, late_frames_ = 1, tail_frames_ = 1;
};

}  // namespace sonora::native::dt
