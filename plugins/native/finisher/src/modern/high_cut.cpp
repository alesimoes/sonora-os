// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/high_cut.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher::modern {

namespace {

constexpr double kButterworthQ = 0.7071067811865476;
constexpr double kMinHz = 20.0;

int order_of(HighCutSlope s) noexcept { return s == HighCutSlope::Db12 ? 2 : s == HighCutSlope::Db24 ? 4 : 8; }

bool same(const HighCutAsk& a, const HighCutAsk& b) noexcept {
    // Off is off whatever the slope.
    if (high_cut_neutral(a) || high_cut_neutral(b)) return high_cut_neutral(a) == high_cut_neutral(b);
    return a.hz == b.hz && a.slope == b.slope;
}

}  // namespace

bool high_cut_neutral(const HighCutAsk& ask) noexcept {
    return !std::isfinite(ask.hz) || ask.hz >= kHighCutOffHz;
}

bool HighCutStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    if (!(sample_rate > 0.0) || channels == 0) return false;
    ramp_ = s19_ramp_samples(sample_rate);
    reset();
    return true;
}

void HighCutStage::reset() noexcept {
    if (!(rate_ > 0.0)) return;
    const dsp::SvfCoeffs id = matched_svf({dsp::Shape::LowPass, top_hz(), kButterworthQ, 0.0}, rate_, true);
    for (RampedSvf& s : sections_) s.reset(id);
    aimed_ = HighCutAsk{};
}

double HighCutStage::top_hz() const noexcept { return kS19MaxFreqRatio * rate_; }

bool HighCutStage::idle() const noexcept {
    for (const RampedSvf& s : sections_)
        if (!s.idle()) return false;
    return true;
}

void HighCutStage::aim(const HighCutAsk& ask) noexcept {
    dsp::FilterSpec specs[kSections + 1];
    int n = 0;
    const bool off = high_cut_neutral(ask);
    const double hz = off ? top_hz() : std::clamp(static_cast<double>(ask.hz), kMinHz, top_hz());
    if (!off) n = dsp::butterworth_sections(order_of(ask.slope), false, hz, specs);
    for (std::uint32_t k = 0; k < kSections; ++k) {
        const bool used = static_cast<int>(k) < n;
        // An unused section keeps the corner's poles and mixes the input only.
        const dsp::FilterSpec spec = used ? specs[k] : dsp::FilterSpec{dsp::Shape::LowPass, hz, kButterworthQ, 0.0};
        sections_[k].aim(matched_svf(spec, rate_, !used), ramp_);
    }
    aimed_ = ask;
}

void HighCutStage::process(float* const* io, std::uint32_t frames, const HighCutAsk& ask) noexcept {
    if (!(rate_ > 0.0) || frames == 0) return;
    if (high_cut_neutral(ask) && idle()) return;  // off and settled: untouched
    if (!same(ask, aimed_)) aim(ask);
    for (RampedSvf& s : sections_) s.run(io, frames, channels_);
}

}  // namespace sonora::finisher::modern
