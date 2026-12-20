// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/low_cut.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher {

namespace {
constexpr double kPi = 3.14159265358979323846;
}  // namespace

bool LowCut::prepare(double rate, std::uint32_t channels) {
    if (!(rate > 0.0) || channels == 0 || channels > kMaxChannels) return false;
    rate_ = rate;
    channels_ = channels;
    mix_.set_ramp_samples(static_cast<std::uint32_t>(std::lround(kLowCutFadeMs * 1e-3 * rate)));
    reset(true, kLowCutDefaultHz);
    return true;
}

void LowCut::design(double hz, std::array<dsp::SvfCoeffs, kSections>& c) const noexcept SONORA_RT {
    dsp::FilterSpec spec[5];
    dsp::butterworth_sections(2 * kSections, true, hz, spec);
    for (int s = 0; s < kSections; ++s) c[s] = dsp::to_svf(dsp::design_matched(spec[s], rate_));
}

void LowCut::reset(bool on, double hz) noexcept SONORA_RT {
    hz_ = std::clamp(std::isfinite(hz) ? hz : kLowCutDefaultHz, kLowCutMinHz, kLowCutMaxHz);
    std::array<dsp::SvfCoeffs, kSections> c;
    design(hz_, c);
    for (int s = 0; s < kSections; ++s) ramps_[s].set(c[s]);
    for (auto& ch : state_)
        for (auto& st : ch) st.reset();
    mix_.reset(on ? 1.0 : 0.0);
}

void LowCut::set(bool on, double hz, std::uint32_t ramp) noexcept SONORA_RT {
    mix_.set_target(on ? 1.0 : 0.0);
    hz = std::clamp(std::isfinite(hz) ? hz : hz_, kLowCutMinHz, kLowCutMaxHz);
    if (hz == hz_) return;
    hz_ = hz;
    std::array<dsp::SvfCoeffs, kSections> c;
    design(hz_, c);
    for (int s = 0; s < kSections; ++s) ramps_[s].ramp_to(c[s], std::max<std::uint32_t>(ramp, 1));
}

void LowCut::process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT {
    for (std::uint32_t i = 0; i < frames; ++i) {
        const dsp::SvfState::Derived& d0 = ramps_[0].next();
        const dsp::SvfState::Derived& d1 = ramps_[1].next();
        // A raised-cosine fade: its slope is continuous at both ends, so the
        // fade has no corner (a linear one doubled the second difference of
        // a 150 Hz sine at its start, test_low_cut).
        const double m = 0.5 - 0.5 * std::cos(kPi * mix_.next());
        for (std::uint32_t c = 0; c < channels_; ++c) {
            const double x = in[c][i];
            const double y = state_[c][1].tick(d1, state_[c][0].tick(d0, x));
            out[c][i] = static_cast<float>(x + m * (y - x));
        }
    }
}

}  // namespace sonora::finisher
