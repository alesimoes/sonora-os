// SPDX-License-Identifier: GPL-3.0-or-later
//
// Design (ADR-0411). The curve is tanh(g x + b): the bias b makes even
// harmonics beside the odd ones. It is played through first-order
// antiderivative anti-aliasing (Parker, Zavalishin, Le Bivic, DAFx-16; Bilbao,
// Esqueda, Parker, Valimaki, IEEE SPL 2017; common/dsp/adaa.h). The filters
// are Vicanek matched second-order sections on the trapezoidal SVF
// (common/dsp/biquad.h).
#include "exciter_core.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::exciter {

namespace {

constexpr double kBias = 0.35;
constexpr double kMaxDriveDb = 24.0;
// tanh is 1 to the last bit of a float past 16, and the table holds its end
// values outside; 8193 nodes put the interpolation error near -116 dB.
constexpr double kTableEdge = 16.0;
constexpr std::uint32_t kTablePoints = 8193;
// The high side's second high-pass sits two octaves under Tune, and the low
// side's too: it takes out the curve's DC and difference tones without turning
// the band against the dry signal at Tune (a second filter at Tune would
// notch there).
constexpr double kDcRatio = 0.25;
constexpr double kDcFloorHz = 15.0;
// The low side keeps up to the fourth harmonic of Tune.
constexpr double kLowTopRatio = 4.0;

dsp::SvfCoeffs design(dsp::Shape shape, double hz, double rate) noexcept SONORA_RT {
    dsp::FilterSpec spec;
    spec.shape = shape;
    spec.freq_hz = std::min(hz, dsp::kMaxFreqRatio * rate);
    return dsp::to_svf(dsp::design_matched(spec, rate));
}

}  // namespace

SideGain side_gain(double drive_percent, double mix_percent) noexcept {
    const double g = dsp::db_to_gain(kMaxDriveDb * drive_percent * 0.01);
    // Small signals come out at sqrt(g), a saturated one at 1/sqrt(g): Drive
    // gets denser and a little louder, never 24 dB louder.
    const double sech2 = 1.0 - std::tanh(kBias) * std::tanh(kBias);
    return {g, mix_percent * 0.01 / (std::sqrt(g) * sech2)};
}

bool SideChain::prepare(double rate) noexcept {
    rate_ = rate;
    const auto curve = [](double u) { return std::tanh(u); };
    for (Channel& c : ch_) {
        if (!c.high_curve.build(curve, -kTableEdge, kTableEdge, kTablePoints)) return false;
        if (!c.low_curve.build(curve, -kTableEdge, kTableEdge, kTablePoints)) return false;
    }
    rest_ = ch_[0].high_curve.eval(kBias);
    reset();
    return true;
}

void SideChain::reset() noexcept {
    // The next tune() sets the filters afresh, ending any ramp a reset cut off.
    high_hz_ = low_hz_ = 0.0;
    for (Channel& c : ch_) {
        c.high_pre.reset();
        c.high_post.reset();
        c.low_pre.reset();
        c.low_dc.reset();
        c.low_post.reset();
        c.high_flat.reset();
        c.high_curve.reset(kBias);
        c.low_curve.reset(kBias);
    }
}

void SideChain::tune(double high_hz, double low_hz, std::uint32_t samples) noexcept {
    if (high_hz != high_hz_) {
        high_hz_ = high_hz;
        high_pre_.ramp_to(design(dsp::Shape::HighPass, high_hz, rate_), samples);
        high_post_.ramp_to(design(dsp::Shape::HighPass, std::max(kDcFloorHz, high_hz * kDcRatio), rate_), samples);
    }
    if (low_hz != low_hz_) {
        low_hz_ = low_hz;
        low_pre_.ramp_to(design(dsp::Shape::LowPass, low_hz, rate_), samples);
        low_dc_.ramp_to(design(dsp::Shape::HighPass, std::max(kDcFloorHz, low_hz * kDcRatio), rate_), samples);
        low_post_.ramp_to(design(dsp::Shape::LowPass, low_hz * kLowTopRatio, rate_), samples);
    }
}

double SideChain::shape(dsp::ValveCurve& curve, double x, const SideGain& g) const noexcept {
    return (curve.process(g.drive * x + kBias) - rest_) * g.level;
}

void SideChain::tick(double* const* x, std::uint32_t at, std::uint32_t channels, const SideGain& high,
                     const SideGain& low) noexcept {
    const dsp::SvfState::Derived hp = high_pre_.next(), hq = high_post_.next();
    const dsp::SvfState::Derived lp = low_pre_.next(), ld = low_dc_.next(), lq = low_post_.next();
    for (std::uint32_t c = 0; c < channels; ++c) {
        Channel& s = ch_[c];
        const double in = x[c][at];
        const double h = s.high_post.tick(hq, s.high_flat.tick(shape(s.high_curve, s.high_pre.tick(hp, in), high)));
        const double l = shape(s.low_curve, s.low_pre.tick(lp, in), low);
        x[c][at] = h + s.low_post.tick(lq, s.low_dc.tick(ld, l));
    }
}

}  // namespace sonora::native::exciter
