// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio state of AS Channel's filters and bands: coefficients moved at
// control rate on state-variable filters (biquad.h), one state per channel.
#pragma once

#include <cstdint>

#include "eq_design.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/smoothing.h"

namespace sonora::native::channel {

class EqSection {
public:
    void prepare(double sample_rate) noexcept;
    void reset() noexcept SONORA_RT;
    // New targets, reached over `samples` (0: at once).
    void design(const EqControls& c, std::uint32_t samples) noexcept SONORA_RT;
    // Once per sample, before the channels.
    void tick() noexcept SONORA_RT;

    // The high and low pass, each crossfaded in and out as it leaves OFF.
    double filters(std::uint32_t channel, double x) noexcept SONORA_RT;
    // The four bands.
    double bands(std::uint32_t channel, double x) noexcept SONORA_RT;

private:
    static constexpr std::uint32_t kMaxCh = 2;
    double rate_ = 48000.0;
    dsp::SvfRamp ramp_[kSections];
    const dsp::SvfState::Derived* now_[kSections] = {};
    dsp::SvfState state_[kMaxCh][kSections];
    dsp::LinearSmoother hpf_on_, lpf_on_;
    double hpw_ = 0.0, lpw_ = 0.0;
};

}  // namespace sonora::native::channel
