// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Tone stage (ADR-0356 section 17; plan finisher.role_rack
// 11e): one signed `tilt` knob, -100..+100 %, Modern Master only, after
// `level_match` and the A/B `match` (both measure before it) and before the
// Trim, Loudness and the true-peak ceiling.
//
//   in -> high shelf (4.5 kHz, Q 0.707, 0.06 dB per %)
//      -> bell (80 Hz, Q 0.8, -0.015 dB per %) -> out
//
// The numbers are the seed's `tone_curve` (ToneCurve). Each gain is linear
// in `tilt` and exactly 0 dB at 0. Both sections are matched designs
// (M. Vicanek, "Matched Second Order Digital Filters", 2016; dsp/biquad.h),
// so the 4.5 kHz shelf does not cramp at 44.1 kHz, run as trapezoidal SVFs
// (A. Simper, "Linear trap SVF", 2013): minimum phase, zero latency.
//
// Transitions (reviewer note b on plan 11e): a wet/dry fade of one filter
// set can only switch the stage on and off; it cannot move from one non-zero
// tilt to another. Here every change, on, off or tilt to tilt, is the same
// device: the SVF coefficients (g, k, m0, m1, m2) of both sections move
// linearly from where they are to the new target's over `smoothing_ms`
// (20 ms; dsp::SvfRamp). Every intermediate (g > 0, k > 0) is a stable
// filter and the SVF state keeps its meaning across a change, so a step of
// the knob is a 20 ms glide of the response, never a step of the output.
// The design at tilt 0 is the exact identity (m0 = 1, m1 = m2 = 0 whatever
// the state), so waking from and going back to sleep are seamless, and a
// settled tilt 0 leaves the buffer untouched (bit-identical).
//
// Real time: nothing allocates after prepare(). A change of the knob
// designs two matched sections in process() (dsp::design_matched and
// dsp::to_svf are SONORA_RT: arithmetic only), once per change, not per sample.
#pragma once

#include <array>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/finisher/modern/profile_schema2.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr float kTiltMaxPercent = 100.0f;

// The two sections' gains at `tilt_percent` (tests and the editor's readout).
struct ToneSettings {
    double shelf_db = 0.0, bell_db = 0.0;
};
ToneSettings tone_settings(const ToneCurve& curve, float tilt_percent) noexcept SONORA_RT;

class ToneStage {
public:
    // Control thread. A curve that is absent or `gated` builds nothing: the
    // stage stays inert (active() false, process() returns at once).
    bool prepare(const ToneCurve& curve, double sample_rate, std::uint32_t channels);
    void reset() noexcept SONORA_RT;
    bool active() const noexcept { return built_; }
    bool asleep() const noexcept { return asleep_; }

    // Audio thread, in place. `tilt_percent` is the target (a non-finite
    // value reads 0); the glide starts from where the last block ended.
    void process(float* const* io, std::uint32_t frames, float tilt_percent) noexcept SONORA_RT;

private:
    static constexpr std::uint32_t kMaxChannels = 2;
    void aim(float tilt) noexcept SONORA_RT;
    dsp::SvfCoeffs design(dsp::Shape shape, double hz, double q, double gain_db) const noexcept SONORA_RT;

    ToneCurve curve_;
    double rate_ = 48000.0;
    std::uint32_t channels_ = 0, ramp_ = 0;
    bool built_ = false, asleep_ = true;
    float aimed_ = 0.0f;
    dsp::SvfRamp shelf_, bell_;
    std::array<dsp::SvfState, kMaxChannels> shelf_state_{}, bell_state_{};
};

}  // namespace sonora::finisher::modern
