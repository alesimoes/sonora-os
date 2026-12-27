// SPDX-License-Identifier: GPL-3.0-or-later
//
// A feedback delay network that keeps the side a sound came from, for the
// spaces of AS Reverb. Fdn (fdn.h) feeds both inputs to every line through
// one 16 x 16 Hadamard matrix, so a source on the left rings as one on the
// right does, and its fixed lines leave a tail of steady modes.
//
// - Two halves of eight lines. The left input enters the first and the left
//   output reads it; the right, the second. Each half is mixed by an 8 x 8
//   Hadamard matrix with its rows reordered, and the halves then exchange
//   energy by a rotation of angle asin(coupling):
//       a' = c A a + s B b,   b' = s A a - c B b,   c^2 + s^2 = 1.
//   A and B are orthogonal, so the whole is orthogonal for any coupling, and
//   with unity line gains the network is lossless (Schlecht and Habets, "On
//   lossless feedback delay networks", IEEE TSP 65(6), 2017). A small
//   coupling keeps the early tail on its side; the late tail is even.
// - Every read point swings slowly, each line at its own rate and phase, by
//   third-order Lagrange interpolation, so no mode stands still long enough
//   to ring (J. Dattorro, "Effect Design, Part 1", JAES 45(9), 1997, on
//   modulated tanks). Interpolation costs some treble above about 8 kHz on
//   each pass, so the tail there is a little shorter than designed. As
//   freeze closes the swing goes to nothing, the reads land on whole
//   samples, and the network is lossless again.
// - Absorption per line is fdn.h's design_line().
// - reset() does not clear the lines. It forgets them: a count of samples
//   since the reset makes older ones read as zero, so a processor can switch
//   to this network on the audio thread at a fixed small cost.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/fdn.h"
#include "sonora/rt.h"

namespace sonora::dsp {

class SpaceFdn {
public:
    static constexpr std::uint32_t kLines = 16, kHalf = 8;
    static constexpr std::uint32_t kControl = 32;  // samples between two steps of the swing
    static constexpr double kMinSeconds = 0.025, kMaxSeconds = 0.083;  // at scale 1
    static constexpr double kMaxSwingSeconds = 0.0008;

    // Distinct primes, geometric between the two lengths above times `scale`,
    // dealt to the halves so both span the whole range. Not real-time.
    static void lengths_for(double scale, double sample_rate, std::uint32_t* out);

    // Allocates for lines of up to max_length samples and the swing.
    void prepare(double sample_rate, std::uint32_t max_length);
    void reset() noexcept SONORA_RT;

    void set_coupling(double s) noexcept SONORA_RT;  // 0 .. 1
    // As Fdn: at once, or a crossfade that a later call waits for.
    void set_lengths(const std::uint32_t* lengths, std::uint32_t fade_samples, bool jump) noexcept SONORA_RT;
    bool fading() const noexcept SONORA_RT { return fade_pos_ < fade_len_; }
    const std::uint32_t* lengths() const noexcept SONORA_RT { return cur_; }
    void set_decay(const DecaySpec& spec, std::uint32_t ramp) noexcept SONORA_RT;
    void set_swing(double seconds) noexcept SONORA_RT;  // peak, up to kMaxSwingSeconds

    // One sample. freeze as in Fdn: at 1 no absorption, no swing, no input.
    void tick(double in_l, double in_r, double freeze, double& out_l, double& out_r) noexcept SONORA_RT;

    // The energy the lines hold. Not real-time; for the losslessness test.
    double state_energy() const noexcept;

private:
    float at(std::uint32_t line, std::uint32_t back) const noexcept SONORA_RT {
        return back < age_ ? buf_[line][(pos_ - back) & mask_] : 0.0f;
    }
    double read(std::uint32_t line, double back) const noexcept SONORA_RT;
    void step_swing(double freeze) noexcept SONORA_RT;

    double fs_ = 48000.0;
    std::vector<float> buf_[kLines];
    std::uint32_t mask_ = 0, pos_ = 0;
    std::uint32_t age_ = 0;  // samples written since reset(), held at the buffer's length
    std::uint32_t cur_[kLines] = {}, old_[kLines] = {};
    std::uint32_t fade_pos_ = 0, fade_len_ = 0;
    double c_ = 1.0, s_ = 0.0;

    double swing_ = 0.0;  // peak, in samples
    double phase_[kLines] = {}, off_[kLines] = {}, off_inc_[kLines] = {};
    std::uint32_t ctl_left_ = 0;

    double gain_[kLines] = {}, gain_inc_[kLines] = {}, gain_tgt_[kLines] = {};
    std::uint32_t gain_left_ = 0;
    SvfRamp low_ramp_[kLines], high_ramp_[kLines];
    SvfState low_[kLines], high_[kLines];
};

}  // namespace sonora::dsp
