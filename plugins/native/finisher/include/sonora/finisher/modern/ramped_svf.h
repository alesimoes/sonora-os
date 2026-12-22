// SPDX-License-Identifier: GPL-3.0-or-later
//
// One second-order section of the section 19 stages (ADR-0356; plan
// finisher.role_rack 11h, 5.1-5.3): a matched design (M. Vicanek, "Matched
// Second Order Digital Filters", 2016) run as a trapezoidal SVF (A. Simper,
// "Linear trap SVF", 2013), its coefficients moved linearly to every new
// target over the ramp (dsp::SvfRamp), as tone.h does. Every intermediate
// (g > 0, k > 0) is a stable filter, so a step of a knob is a glide of the
// response, never a step of the output.
//
// The identity (m0 = 1, m1 = m2 = 0) is the "off" design: the ramp into it
// keeps the poles, and once it has settled there the section goes idle,
// forgets its state and leaves the buffer untouched (bit-identical). Waking
// starts from the identity with a clean state, so the first sample is dry.
//
// Real time: arithmetic only, nothing allocates.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline bool svf_identity(const dsp::SvfCoeffs& c) noexcept {
    return c.m0 == 1.0 && c.m1 == 0.0 && c.m2 == 0.0;
}

// The matched design of `spec`, or its poles with the identity mix when
// `identity` (the off target a ramp glides into).
inline dsp::SvfCoeffs matched_svf(const dsp::FilterSpec& spec, double rate, bool identity) noexcept SONORA_RT {
    dsp::SvfCoeffs c = dsp::to_svf(dsp::design_matched(spec, rate));
    if (identity) c.m0 = 1.0, c.m1 = 0.0, c.m2 = 0.0;
    return c;
}

class RampedSvf {
public:
    static constexpr std::uint32_t kMaxChannels = 2;

    // Idle at `identity` (its poles are where a wake glides from).
    void reset(const dsp::SvfCoeffs& identity) noexcept SONORA_RT {
        ramp_.set(identity);
        for (auto& s : state_) s.reset();
        idle_ = true;
    }
    bool idle() const noexcept { return idle_; }

    void aim(const dsp::SvfCoeffs& target, std::uint32_t samples) noexcept SONORA_RT {
        if (idle_ && svf_identity(target)) {
            ramp_.set(target);  // nothing to glide out of: stay asleep
            return;
        }
        idle_ = false;
        ramp_.ramp_to(target, samples);
    }

    // In place on `channels` (at most two) channels.
    void run(float* const* io, std::uint32_t frames, std::uint32_t channels) noexcept SONORA_RT {
        if (idle_) return;
        const std::uint32_t nc = channels < kMaxChannels ? channels : kMaxChannels;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const dsp::SvfState::Derived& d = ramp_.next();
            for (std::uint32_t c = 0; c < nc; ++c) {
                // A non-finite input reads silence: one NaN would poison the state.
                const double x = std::isfinite(io[c][i]) ? static_cast<double>(io[c][i]) : 0.0;
                io[c][i] = static_cast<float>(state_[c].tick(d, x));
            }
        }
        if (!ramp_.moving() && svf_identity(ramp_.current())) {
            idle_ = true;
            for (auto& s : state_) s.reset();
        }
    }

private:
    dsp::SvfRamp ramp_;
    std::array<dsp::SvfState, kMaxChannels> state_{};
    bool idle_ = true;
};

// The 20 ms every section 19 change glides over.
inline constexpr double kS19RampMs = 20.0;
inline std::uint32_t s19_ramp_samples(double rate) noexcept {
    return static_cast<std::uint32_t>(std::lround(kS19RampMs * 0.001 * rate));
}

// Highest corner a section 19 filter is designed at (plan 11h 5.1): 0.45 fs.
inline constexpr double kS19MaxFreqRatio = 0.45;

}  // namespace sonora::finisher::modern
