// SPDX-License-Identifier: GPL-3.0-or-later
//
// The spaces of AS Reverb (reverb.h, Space): everything between the input
// and the width control for Plate, Chamber, Room and Hall. Classic does not
// run any of it.
//
//   input -> its side scaled by Spread -> pre-delay line
//     -> early reflections, at the space's own times, scaled by Size
//     -> four allpasses -> SpaceFdn (space_fdn.h)
//
// A space is a row of numbers (space_stage.cpp): the range of line lengths
// Size sweeps, how fast the sides mix, when the late sound starts and where
// the first reflections fall. They are design choices, tried in a numerical
// model on 2026-12-27; no measured room and no other product stands behind
// them.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/space_fdn.h"
#include "sonora/rt.h"

namespace sonora::native::reverb {

class SpaceStage {
public:
    static constexpr std::uint32_t kAllpasses = 4;
    static constexpr std::uint32_t kEarly = 5, kCross = 4;
    static constexpr std::uint32_t kTaps = kEarly + kCross + 1;  // the last feeds the late sound

    // What the parameters ask for; read by snap() and control().
    struct Settings {
        int space = 0;                   // reverb::kPlate .. kHall
        std::uint32_t size_percent = 0;  // 0 .. 100
        std::uint32_t predelay = 0;      // samples
        double motion = 0.0;             // 0 .. 1
        dsp::DecaySpec decay;
    };

    // Allocates. `diffuser_ms` are the processor's, for both channels.
    void prepare(double sample_rate, std::uint32_t max_predelay, const double (&diffuser_ms)[2][kAllpasses]);
    // Forgets what sounded and takes the settings at once: a reset, or the
    // bottom of the fade that switches spaces. Fixed, small cost.
    void start(const Settings& to) noexcept SONORA_RT;
    // Takes them at once and keeps what sounds (a value set out of playback).
    void snap(const Settings& to) noexcept SONORA_RT;
    // Every `ramp` samples. New times crossfade over `fade` samples; Size
    // waits while `frozen`, as the network must not lose energy (reverb.cpp).
    void control(const Settings& to, bool decay_moving, bool frozen, std::uint32_t ramp, std::uint32_t fade) noexcept SONORA_RT;

    void tick(double in_l, double in_r, double diffusion_g, double spread, double freeze, double& out_l,
              double& out_r) noexcept SONORA_RT;

private:
    const std::uint32_t* lengths(int space, std::uint32_t size_percent) const noexcept SONORA_RT;
    void tap_times(const Settings& s, std::uint32_t (&out)[2][kTaps]) const noexcept SONORA_RT;
    float back(int channel, std::uint32_t samples) const noexcept SONORA_RT {
        return samples < age_ ? pre_[channel][(pos_ - samples) & mask_] : 0.0f;
    }
    double tap(int source, int channel, std::uint32_t t, double w) const noexcept SONORA_RT;

    double fs_ = 48000.0;
    std::vector<std::uint32_t> table_;  // spaces x 101 sizes x lines
    std::vector<float> pre_[2];
    std::uint32_t mask_ = 0, pos_ = 0, age_ = 0;  // as SpaceFdn: a reset forgets, it does not clear
    std::uint32_t cur_[2][kTaps] = {}, old_[2][kTaps] = {};
    std::uint32_t fade_pos_ = 0, fade_len_ = 0;
    std::uint32_t size_ = 0;  // the size the taps and the lines have
    int space_ = 1;
    dsp::SchroederAllpass ap_[2][kAllpasses];
    dsp::SpaceFdn fdn_;
    double air_step_ = 1.0, air_[2] = {0.0, 0.0};
};

}  // namespace sonora::native::reverb
