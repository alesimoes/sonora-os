// SPDX-License-Identifier: GPL-3.0-or-later
#include "eq_section.h"

#include <cmath>

namespace sonora::native::channel {

namespace {
constexpr double kFilterFadeSeconds = 0.010;
}

void EqSection::prepare(double sample_rate) noexcept {
    rate_ = sample_rate;
    const auto n = static_cast<std::uint32_t>(std::lround(kFilterFadeSeconds * rate_));
    hpf_on_.set_ramp_samples(n);
    lpf_on_.set_ramp_samples(n);
}

void EqSection::reset() noexcept {
    for (auto& channel : state_)
        for (auto& s : channel) s.reset();
    hpf_on_.reset(hpf_on_.target());
    lpf_on_.reset(lpf_on_.target());
}

void EqSection::design(const EqControls& c, std::uint32_t samples) noexcept {
    const double hp = hpf_on(c.hpf_freq) ? 1.0 : 0.0, lp = lpf_on(c.lpf_freq) ? 1.0 : 0.0;
    if (samples == 0) {
        hpf_on_.reset(hp);
        lpf_on_.reset(lp);
    } else {
        // set_target restarts the ramp, so only on a change.
        if (hp != hpf_on_.target()) hpf_on_.set_target(hp);
        if (lp != lpf_on_.target()) lpf_on_.set_target(lp);
    }
    for (int s = 0; s < kSections; ++s) {
        const auto k = dsp::to_svf(dsp::design_matched(section_spec(c, s), rate_));
        if (samples == 0) ramp_[s].set(k);
        else ramp_[s].ramp_to(k, samples);
    }
}

void EqSection::tick() noexcept {
    for (int s = 0; s < kSections; ++s) now_[s] = &ramp_[s].next();
    hpw_ = hpf_on_.next();
    lpw_ = lpf_on_.next();
}

double EqSection::filters(std::uint32_t channel, double x) noexcept {
    dsp::SvfState* s = state_[channel];
    x += hpw_ * (s[kSecHpf].tick(*now_[kSecHpf], x) - x);
    x += lpw_ * (s[kSecLpf].tick(*now_[kSecLpf], x) - x);
    return x;
}

double EqSection::bands(std::uint32_t channel, double x) noexcept {
    dsp::SvfState* s = state_[channel];
    for (int k = kSecLf; k < kSections; ++k) x = s[k].tick(*now_[k], x);
    return x;
}

}  // namespace sonora::native::channel
