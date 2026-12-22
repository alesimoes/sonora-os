// SPDX-License-Identifier: GPL-3.0-or-later
//
// The high cut (ADR-0356 section 19; plan finisher.role_rack 11h, 5.1-5.2):
// one class for the Master's Air stage and the Track's tail. Params
// `hicut_hz` (4-22 kHz, 22 kHz = off) and `hicut_slope` (12/24/48 dB/oct).
//
// A Butterworth low-pass of order 2/4/8 (1, 2 or 4 second-order sections,
// dsp::butterworth_sections), each section a matched design (Vicanek 2016)
// so the corner does not cramp near Nyquist, run as an SVF (ramped_svf.h).
// An "on" corner is clamped to 0.45 fs (at 44.1 kHz, 19.8 kHz); "Off" is
// never clamped. Every change (on, off, corner, slope) glides all four
// sections over 20 ms; sections a slope does not use glide to the identity.
// A settled off runs nothing, bit-identical. IIR only: latency 0 always.
//
// Real time: nothing allocates after prepare().
#pragma once

#include <cstdint>

#include "sonora/finisher/modern/ramped_svf.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr float kHighCutOffHz = 22000.0f;  // the top of the range reads "Off"

enum class HighCutSlope : std::uint32_t { Db12 = 0, Db24 = 1, Db48 = 2 };

struct HighCutAsk {
    float hz = kHighCutOffHz;
    HighCutSlope slope = HighCutSlope::Db24;
};

// Off: at (or above) the top of the range, or not a number. The slope does
// not matter when the cut is off.
bool high_cut_neutral(const HighCutAsk& ask) noexcept SONORA_RT;

class HighCutStage {
public:
    // Control thread. False with no channels or no sample rate.
    bool prepare(double sample_rate, std::uint32_t channels) noexcept;
    void reset() noexcept SONORA_RT;
    // Audio thread, in place.
    void process(float* const* io, std::uint32_t frames, const HighCutAsk& ask) noexcept SONORA_RT;
    // Every section settled at the identity: process() leaves the buffer untouched.
    bool idle() const noexcept;

private:
    static constexpr std::uint32_t kSections = 4;
    void aim(const HighCutAsk& ask) noexcept SONORA_RT;
    double top_hz() const noexcept;  // 0.45 fs

    double rate_ = 0.0;
    std::uint32_t channels_ = 0, ramp_ = 0;
    HighCutAsk aimed_;
    RampedSvf sections_[kSections];
};

}  // namespace sonora::finisher::modern
