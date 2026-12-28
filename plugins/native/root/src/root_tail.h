// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root's tail (ADR-0413 section 4): one resonator per note, mono. A new
// note takes another resonator, so the one before rings out at its own pitch
// instead of being bent to the new one.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::root {

class RootTail {
public:
    void prepare(double sample_rate) noexcept;
    void reset() noexcept;
    // Every `frames` samples: the note to feed (0: none) and the T60.
    void control(double hz, double t60_s, std::uint32_t frames) noexcept SONORA_RT;
    double tick(double x) noexcept SONORA_RT;

private:
    struct Ring {
        double hz = 0.0;  // 0: silent and free
        dsp::SvfRamp filter;
        dsp::SvfState state;
        double feed = 0.0, last = 0.0;
        double t60 = 0.0;           // the Tail its filter was made for
        std::uint32_t left = 0;     // samples until it is inaudible, once released
        std::uint64_t released = 0;  // order of release
    };
    static constexpr std::size_t kRings = 6;

    void take(double hz, double t60_s) noexcept;
    void release(double t60_s) noexcept;

    std::array<Ring, kRings> rings_;
    int current_ = -1;
    std::uint64_t releases_ = 0;
    double fs_ = 48000.0, t60_ = 0.0, feed_step_ = 0.0;
    double residue_ = 0.0, residue_fall_ = 0.0;
};

}  // namespace sonora::native::root
