// SPDX-License-Identifier: GPL-3.0-or-later
#include "spring_line.h"

#include <algorithm>
#include <cmath>

namespace sonora::native::spring {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kReferenceHz = 1000.0;

// |b0 + b1 z^-1 + b2 z^-2| squared at z = e^jw.
double power_at(double b0, double b1, double b2, double w) noexcept {
    const double re = b0 + b1 * std::cos(w) + b2 * std::cos(2.0 * w);
    const double im = b1 * std::sin(w) + b2 * std::sin(2.0 * w);
    return re * re + im * im;
}
}  // namespace

void SpringLine::prepare(double sample_rate) {
    rate_ = sample_rate;
    loop_.prepare(static_cast<std::uint32_t>(std::ceil(kMaxRoundTripSeconds * sample_rate)));
    ring_.assign(static_cast<std::size_t>(kSections) * kMaxStretch, 0.0f);
    last_.assign(kSections, 0.0f);
    out_.assign(kSections, 0.0f);
}

void SpringLine::configure(const SpringShape& s) noexcept {
    // D(z) = z^-stretch * (a2 + z^-1) / (1 + a2 z^-1), the first-order
    // all-pass carrying a fraction in [0.5, 1.5) where its delay is flattest.
    const double k = rate_ / (2.0 * s.transition_hz);
    const double whole = std::clamp(std::floor(k - 0.5), 1.0, static_cast<double>(kMaxStretch));
    const double fraction = std::clamp(k - whole, 0.1, 1.5);
    stretch_ = static_cast<std::uint32_t>(whole);
    a2_ = static_cast<float>((1.0 - fraction) / (1.0 + fraction));
    a1_ = static_cast<float>(s.dispersion);
    round_trip_s_ = s.round_trip_s;
    // The chain's group delay at 1 kHz comes out of the loop's delay.
    const double phase = k * 2.0 * kPi * kReferenceHz / rate_;
    const double a = s.dispersion;
    const double chain = kSections * k * (1.0 - a * a) / (1.0 + a * a + 2.0 * a * std::cos(phase));
    const double line = s.round_trip_s * rate_ - chain;
    delay_ = static_cast<std::uint32_t>(std::clamp(std::round(line), 1.0, static_cast<double>(loop_.capacity())));
    low_pass_ = dsp::design_matched({dsp::Shape::LowPass, s.transition_hz * 0.9, 0.7071067811865476, 0.0}, rate_);
    const double w = 2.0 * kPi * kReferenceHz / rate_;
    const dsp::BiquadCoeffs& c = low_pass_;
    loss_ = std::sqrt(power_at(c.b0, c.b1, c.b2, w) / power_at(1.0, c.a1, c.a2, w));
    reset();
}

void SpringLine::reset() noexcept {
    loop_.reset();
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    std::fill(last_.begin(), last_.end(), 0.0f);
    std::fill(out_.begin(), out_.end(), 0.0f);
    pos_ = 0;
    loop_low_pass_.reset();
    pickup_low_pass_.reset();
}

double SpringLine::gain_for(double t60_s) const noexcept { return std::pow(10.0, -3.0 * round_trip_s_ / t60_s) / loss_; }

float SpringLine::disperse(float x) noexcept {
    float* ring = &ring_[static_cast<std::size_t>(pos_) * kSections];
    for (std::uint32_t m = 0; m < kSections; ++m) {
        const float u = ring[m];
        const float d = a2_ * (u - out_[m]) + last_[m];
        last_[m] = u;
        out_[m] = d;
        const float v = x - a1_ * d;
        ring[m] = v;
        x = a1_ * v + d;
    }
    pos_ = pos_ + 1 == stretch_ ? 0 : pos_ + 1;
    return x;
}

float SpringLine::tick(float x, float gain) noexcept {
    // Read before the push: the round trip is delay_ plus the chain.
    const float end = loop_.read(delay_ - 1);
    const auto back = static_cast<float>(loop_low_pass_.tick(low_pass_, end));
    loop_.push(disperse(x + gain * back));
    return static_cast<float>(pickup_low_pass_.tick(low_pass_, end));
}

}  // namespace sonora::native::spring
