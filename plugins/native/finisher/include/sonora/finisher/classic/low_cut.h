// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's Low Cut (ADR-0356 section 10, owner 2026-12-08): a
// 4th-order (24 dB/octave) Butterworth high-pass at the input, 20-120 Hz,
// on by default at 30 Hz. Two cascaded second-order sections with
// Q = 0.5412 and 1.3066 (butterworth_sections), each run as a trapezoidal
// state-variable filter (A. Zavalishin, "The Art of VA Filter Design",
// 2012, ch. 3-4): its states stay meaningful while its coefficients move,
// so a swept frequency ramps the coefficients every sample without a click.
// Sections from common/dsp's design_matched (real-time safe; at 120 Hz of
// 44.1 kHz any digital design is within a hair of the analog prototype).
// Minimum phase, no latency. The switch crossfades (raised cosine) the filtered and the
// unfiltered signal over kLowCutFadeMs, the filter running all the time, so
// turning it on never starts it from cold.
#pragma once

#include <array>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/rt.h"

namespace sonora::finisher {

inline constexpr double kLowCutMinHz = 20.0;
inline constexpr double kLowCutMaxHz = 120.0;
inline constexpr double kLowCutDefaultHz = 30.0;
inline constexpr double kLowCutFadeMs = 20.0;

class LowCut {
public:
    static constexpr std::uint32_t kMaxChannels = 2;
    static constexpr int kSections = 2;

    bool prepare(double rate, std::uint32_t channels);
    // Jump to a state (prepare, a state restore): no ramp.
    void reset(bool on, double hz) noexcept SONORA_RT;
    // Ramp to it: the frequency over `ramp` samples, the switch over the fade.
    void set(bool on, double hz, std::uint32_t ramp) noexcept SONORA_RT;
    // in and out may alias.
    void process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT;

private:
    void design(double hz, std::array<dsp::SvfCoeffs, kSections>& c) const noexcept SONORA_RT;

    double rate_ = 48000.0;
    std::uint32_t channels_ = 2;
    double hz_ = kLowCutDefaultHz;
    std::array<dsp::SvfRamp, kSections> ramps_{};
    std::array<std::array<dsp::SvfState, kSections>, kMaxChannels> state_{};
    dsp::LinearSmoother mix_;  // 0 = dry, 1 = filtered
};

}  // namespace sonora::finisher
