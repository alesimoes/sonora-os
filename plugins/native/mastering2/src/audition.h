// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 14: the loudness of the master and of what came in, and the ways to
// listen to them (ADR-0389 section 6): A/B at matched loudness, the
// difference, and the mono and phone checks. Every change is a 10 ms
// crossfade. With nothing selected the signal passes untouched.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/loudness.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/native/mastering2.h"
#include "sonora/rt.h"

namespace sonora::native::mastering2 {

struct AuditionModes {
    bool ab = false;
    bool delta = false;
    std::uint32_t check = kCheckOff;
    bool offline = false;  // none of the above, at once
};

class Audition {
public:
    // Not real-time. `latency`: how far the master is behind the input.
    bool prepare(double sample_rate, std::uint32_t max_frames, std::uint32_t channels, std::uint32_t latency);
    void reset() noexcept SONORA_RT;
    // `io`: the master in, what is heard out. `input`: the console's input of
    // the same frames, not delayed.
    void process(float* const* io, const float* const* input, std::uint32_t frames,
                 const AuditionModes& modes) noexcept SONORA_RT;

    const dsp::LoudnessMeter& master() const noexcept { return master_; }
    const dsp::LoudnessMeter& input() const noexcept { return input_; }
    // The gain that brings the input to the master's loudness.
    double match_gain() const noexcept { return gain_; }

private:
    void delay_input(const float* const* input, std::uint32_t frames) noexcept SONORA_RT;
    double wanted_gain() const noexcept SONORA_RT;
    void select(const AuditionModes& modes) noexcept SONORA_RT;
    void listen(float* const* io, std::uint32_t frames, double gain_step) noexcept SONORA_RT;
    double phone(double mono) noexcept SONORA_RT;

    static constexpr std::uint32_t kPhoneSections = 3;

    double rate_ = 48000.0;
    std::uint32_t channels_ = 0, latency_ = 0;
    std::vector<float> line_[2], dry_[2];
    std::uint32_t pos_ = 0;
    dsp::LoudnessMeter master_, input_;
    double gain_ = 1.0;
    // How much of each is heard; what is left of 1 is the master.
    dsp::LinearSmoother ab_, delta_, mono_, phone_;
    dsp::BiquadCoeffs phone_c_[kPhoneSections];
    dsp::BiquadState phone_s_[kPhoneSections];
};

}  // namespace sonora::native::mastering2
