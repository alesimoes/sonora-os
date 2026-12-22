// SPDX-License-Identifier: GPL-3.0-or-later
//
// Level match (ADR-0356 decision 1): the gain that keeps what the Finisher's
// chain puts out as loud as what it was given, so a profile is judged on its
// sound and never on being louder (a louder A always wins an A/B).
//
// The estimate is ITU-R BS.1770-4's short-term loudness, K-weighted
// (dsp::k_weighting), channel-summed, over a 3 s window, of the chain's
// input and of its output, and the gain is the difference, open loop (the
// output measured is the chain's, before this gain, so there is nothing to
// oscillate). Below -60 LUFS (BS.1770's own absolute gate is -70; the
// difference of two noise floors means nothing) the gain is held. It is
// slewed at no more than 1 dB per second and clamped to +-6 dB: a correction
// the ear takes as the processor "breathing" is worse than a level that is
// off by half a dB. The input is delayed by the chain's latency before it is
// measured, so a chain that does nothing reads exactly 0 dB and the gain is
// exactly 1 (identity stays bit-exact).
//
// Why not the A/B match's mean power (tonaltrim/level_match.h): that one is
// for an A/B at a button press and is flat-weighted; this one runs all the
// time and a bass cut that is inaudible to the ear should not read as a
// level change. The two do not interact: the A/B match measures this one's
// output.
//
// Block independence: the meters and the gain advance on an absolute
// 64-sample grid, never on the host's block. Everything is sized at
// prepare(); process() does not allocate.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::finisher {

// One path's K-weighted short-term loudness: 3 s of 128-sample blocks. 128,
// the core's hop, so a host's silent preroll that keeps the core's hop grid
// keeps this one too (a 10 ms block, 480 samples, moved it by up to 2e-5 dB
// in the format drivers' "second instance from saved state" scenario).
class ShortTermLoudness {
public:
    static constexpr std::uint32_t kMaxChannels = 8;
    bool prepare(double rate, std::uint32_t channels);
    void reset() noexcept SONORA_RT;
    void process(const float* const* in, std::uint32_t frames) noexcept SONORA_RT;
    // LUFS of the window as of the last full block; kFloor until one block
    // has been measured.
    double lufs() const noexcept { return lufs_; }
    static constexpr double kFloor = -200.0;

private:
    static constexpr std::uint32_t kSubLen = 128;
    std::uint32_t channels_ = 0, blocks_ = 1, sub_fill_ = 0, pos_ = 0;
    dsp::BiquadCoeffs k1_, k2_;
    std::array<dsp::BiquadState, kMaxChannels> s1_{}, s2_{};
    std::vector<double> ring_;
    double sub_sum_ = 0.0, lufs_ = kFloor;
};

class LoudnessMatch {
public:
    static constexpr double kMaxDb = 6.0;
    static constexpr double kSlewDbPerSecond = 1.0;
    static constexpr double kGateLufs = -60.0;
    static constexpr std::uint32_t kGrid = 64;  // power of two

    // Allocates. `delay`: the chain's latency in samples.
    bool prepare(double rate, std::uint32_t channels, std::uint32_t max_frames, std::uint32_t delay);
    void reset() noexcept SONORA_RT;

    // dry: the chain's input; wet: its output (same frames, same time as the
    // dry delayed by the chain's latency). Fills gains() with the linear
    // gain for each of the frames (frames <= max_frames).
    void process(const float* const* dry, const float* const* wet, std::uint32_t frames) noexcept SONORA_RT;
    const float* gains() const noexcept { return gain_.data(); }
    // The loudness under which the gain is held. Classic keeps kGateLufs;
    // Modern raises it (modern/quiet_floor.h).
    void set_gate_lufs(double lufs) noexcept SONORA_RT { gate_lufs_ = lufs; }
    double gate_lufs() const noexcept { return gate_lufs_; }
    // Where the gain is heading and where it is now, in dB.
    double target_db() const noexcept { return target_db_; }
    double gain_db() const noexcept { return gain_db_; }

private:
    void on_grid() noexcept SONORA_RT;

    std::uint32_t channels_ = 0, delay_ = 0, ring_pos_ = 0;
    double slew_per_grid_ = 0.0;
    ShortTermLoudness dry_, wet_;
    std::vector<std::vector<float>> ring_;     // channels x (delay + 1): the dry, delayed
    std::vector<std::vector<float>> aligned_;  // channels x max_frames: the delayed dry
    std::vector<float> gain_;
    std::uint32_t tick_ = 0;
    double target_db_ = 0.0, gain_db_ = 0.0;
    double gate_lufs_ = kGateLufs;
    double lin_ = 1.0, lin_goal_ = 1.0, step_ = 0.0;
};

}  // namespace sonora::finisher
