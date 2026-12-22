// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track's band Width stage (ADR-0356 section 19; plan finisher.role_rack
// 11h, 5.4), Modern only, after the matches and before the Track's high cut.
// Serial on the summed stereo signal: M/S, the side split in three bands by
// two complementary side crossovers (AS Bass Mono's kernel, ADR-0382):
// below `mono_hz` (20-250 Hz, 20 = off) the side is 0; up to `width_hz`
// (100-2000 Hz, default 400) it is scaled by `width_low` %, above by
// `width_high` % (0-300, default 100). Each crossover is
// Linkwitz-Riley 24 dB/oct (4th order) on the side, IIR, latency 0. The mid is untouched.
//
// Contract slice (PR B): inert, process() touches nothing for any value. PR
// C builds the crossovers, ramps the side gains over 20 ms, and keeps the
// rule fixed here: mono off and both widths at 100 % (settled) runs nothing,
// bit-identical; a mono instance is never touched. Latency 0.
//
// Real time: nothing allocates after prepare().
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr float kMonoOffHz = 20.0f;  // the bottom of the range reads "Off"
inline constexpr float kWidthSplitDefaultHz = 400.0f;
inline constexpr float kWidthNeutralPercent = 100.0f;

struct WidthAsk {
    float mono_hz = kMonoOffHz;
    float split_hz = kWidthSplitDefaultHz;
    float low_percent = kWidthNeutralPercent, high_percent = kWidthNeutralPercent;
};

// Mono off and both widths at 100 %; a non-finite value reads as neutral.
bool width_neutral(const WidthAsk& ask) noexcept SONORA_RT;

class BandWidthStage {
public:
    bool prepare(double sample_rate, std::uint32_t channels) noexcept;
    void reset() noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t frames, const WidthAsk& ask) noexcept SONORA_RT;

private:
    double rate_ = 0.0;
    std::uint32_t channels_ = 0;
};

}  // namespace sonora::finisher::modern
