// SPDX-License-Identifier: GPL-3.0-or-later
#include "mid_section.h"

#include <cmath>

#include "sonora/native/passiveeq.h"

namespace sonora::native::passiveeq {

namespace {
constexpr double kGlideSeconds = 0.020;
}

dsp::FilterSpec mid_spec(int s, double freq_hz, double knob_db, double sample_rate) noexcept {
    const bool dip = s == 1;
    return {dsp::Shape::Peak, std::fmin(freq_hz, 0.45 * sample_rate), dip ? kMidDipQ : kMidPeakQ,
            dip ? -knob_db : knob_db};
}

void FreqGlide::prepare(double sample_rate) noexcept {
    log_hz_.set_ramp_samples(static_cast<std::uint32_t>(std::lround(kGlideSeconds * sample_rate)));
}

void FreqGlide::set(double hz, bool jump) noexcept {
    target_hz_ = hz;
    if (jump) log_hz_.reset(std::log(hz));
    else log_hz_.set_target(std::log(hz));
}

double FreqGlide::advance(std::uint32_t m) noexcept {
    log_hz_.advance(m);
    return current();
}

double FreqGlide::current() const noexcept { return moving() ? std::exp(log_hz_.current()) : target_hz_; }

void MidSection::prepare(double sample_rate, std::uint32_t channels) {
    rate_ = sample_rate;
    state_.assign(channels, {});
    active_.fill(false);
}

void MidSection::reset() noexcept {
    for (auto& ch : state_)
        for (auto& s : ch) s.reset();
}

void MidSection::retune(const Values& freq_hz, const Values& knob_db, std::uint32_t m, bool jump) noexcept {
    for (int s = 0; s < kMidSections; ++s) {
        const auto i = static_cast<std::size_t>(s);
        const bool flat = knob_db[i] == 0.0;
        if (!active_[i]) {
            if (flat) continue;
            // From rest, and from the flat design at this frequency: the
            // identity, so the section comes in without a step.
            for (auto& ch : state_) ch[i].reset();
            ramp_[i].set(dsp::to_svf(dsp::design_matched(mid_spec(s, freq_hz[i], 0.0, rate_), rate_)));
            knob_[i] = 0.0;
            freq_[i] = freq_hz[i];
            active_[i] = true;
        } else if (flat && (jump || knob_[i] == 0.0)) {
            // The ramp to flat ended with the last block.
            active_[i] = false;
            continue;
        }
        if (!jump && knob_[i] == knob_db[i] && freq_[i] == freq_hz[i]) continue;
        knob_[i] = knob_db[i];
        freq_[i] = freq_hz[i];
        const auto c = dsp::to_svf(dsp::design_matched(mid_spec(s, freq_[i], knob_[i], rate_), rate_));
        if (jump) ramp_[i].set(c);
        else ramp_[i].ramp_to(c, m);
    }
}

void MidSection::process(double* work, std::size_t stride, std::uint32_t channels, std::uint32_t m) noexcept {
    for (std::size_t s = 0; s < active_.size(); ++s) {
        if (!active_[s]) continue;
        // The ramp is shared by the channels, so it advances once a sample.
        for (std::uint32_t i = 0; i < m; ++i) {
            const dsp::SvfState::Derived& d = ramp_[s].next();
            for (std::uint32_t c = 0; c < channels; ++c) {
                double& v = work[c * stride + i];
                v = state_[c][s].tick(d, v);
            }
        }
    }
}

}  // namespace sonora::native::passiveeq
