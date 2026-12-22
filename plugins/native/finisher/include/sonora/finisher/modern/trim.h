// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Level trim (ADR-0356 section 17; plan finisher.role_rack
// 11e): a plain gain, -12..+6 dB, Modern Master only, after Tone and before
// Loudness, so the clip sees the trimmed signal. `level_match` and the A/B
// `match` measure before it, so neither gives it back: it is the one place
// after them where the Master moves level down.
//
// The same gain on every channel (no stereo change), no latency. A change
// glides in dB over 20 ms (linear in dB, so equal steps sound equal); at a
// settled 0 dB the stage sleeps and does not touch the buffer
// (bit-identical). No true-peak bound of its own: with the ceiling off and
// `loud` 0, a trim above 0 dB raises peaks unbounded.
#pragma once

#include <cstdint>

#include "sonora/dsp/smoothing.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr float kTrimMinDb = -12.0f;
inline constexpr float kTrimMaxDb = 6.0f;

class TrimStage {
public:
    // Control thread: the ramp length; nothing to allocate.
    void prepare(double sample_rate, std::uint32_t channels, double smoothing_ms = 20.0) noexcept;
    void reset() noexcept SONORA_RT;
    bool asleep() const noexcept { return asleep_; }
    double gain_db_now() const noexcept { return gain_db_.current(); }

    // Audio thread, in place; `trim_db` is the target (non-finite reads 0).
    void process(float* const* io, std::uint32_t frames, float trim_db) noexcept SONORA_RT;

private:
    std::uint32_t channels_ = 0;
    bool asleep_ = true;
    dsp::LinearSmoother gain_db_;
};

}  // namespace sonora::finisher::modern
