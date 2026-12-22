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
// The side, per sample, with S = (L - R) / 2 and M = (L + R) / 2:
//
//   x  = g_mono * LR4low(mono_hz)(S) + LR4high(mono_hz)(S)
//   S' = w_low  * LR4low(width_hz)(x) + w_high * LR4high(width_hz)(x)
//   L' = M + S'', R' = M - S'',  S'' = S + fade * (S' - S)
//
// g_mono is 0 with mono on, 1 off. LR4 legs are in phase and sum to an
// all-pass (ADR-0382), so equal gains scale the side at every frequency in
// magnitude and the bands meet without a notch. With mono off both crossovers
// still run: x is the first one's all-pass, so the topology never switches.
// Every gain (g_mono, w_low, w_high) moves linearly over 20 ms; corners
// glide geometrically over 20 ms in 32-sample steps. The all-pass is not the
// identity, so the stage wakes and sleeps through `fade` (dry -> processed
// side, 20 ms): mono off and both widths at 100 % (settled) runs nothing,
// bit-identical; a mono instance is never touched. Latency 0.
//
// Real time: nothing allocates after prepare().
#pragma once

#include <cstdint>

#include "sonora/native/side_crossover.h"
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
    // Faded out and settled: process() leaves the buffer untouched.
    bool idle() const noexcept { return asleep_; }

    // A value moved linearly to its target over a number of samples.
    struct Ramp {
        double cur = 0.0, inc = 0.0, target = 0.0;
        std::uint32_t left = 0;
        void set(double v) noexcept { cur = target = v, inc = 0.0, left = 0; }
        void to(double v, std::uint32_t n) noexcept;
        double next() noexcept;
    };

private:
    struct Targets {
        double mono, low, high, fade, mono_log, split_log;  // corners in log2(Hz)
    };
    Targets targets_of(const WidthAsk& ask) const noexcept SONORA_RT;
    void wake(const Targets& t) noexcept SONORA_RT;
    void aim(const Targets& t) noexcept SONORA_RT;
    void glide_corners() noexcept SONORA_RT;
    void run(float* l, float* r, std::uint32_t frames) noexcept SONORA_RT;

    double rate_ = 0.0;
    std::uint32_t channels_ = 0, ramp_ = 0;
    bool asleep_ = true;
    Ramp mono_, low_, high_, fade_;
    // Corners in log2(Hz), stepped once per 32 samples.
    Ramp mono_log_, split_log_;
    native::bass_mono::SideCrossover first_, second_;
};

}  // namespace sonora::finisher::modern
