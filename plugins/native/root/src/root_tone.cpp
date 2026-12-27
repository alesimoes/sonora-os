// SPDX-License-Identifier: GPL-3.0-or-later
#include "root_tone.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::root {

namespace {
// The detector's smoothing against the loop's 50 ms: damping about 0.65. Its
// 2f ripple at 82 Hz is 30 dB down before it reaches the frequency.
constexpr double kDetectorTau = 0.030;
constexpr double kLoopTau = 0.050;
// The sine follows a string a little out of tune, never another note.
constexpr double kMaxPull = 0.03;
// Under this share of the input's level the fundamental is not there to follow.
constexpr double kFollowShare = 0.05;
constexpr double kFollowFloor = 1e-5;
}  // namespace

void RootTone::prepare(double fs) noexcept {
    fs_ = fs;
    detector_a_ = 1.0 - dsp::time_constant_coeff(kDetectorTau, fs);
    reset();
}

void RootTone::reset() noexcept {
    sin_ = step_sin_ = 0.0;
    cos_ = step_cos_ = 1.0;
    in_phase_ = quadrature_ = 0.0;
}

void RootTone::control(double hz, double input_amplitude) noexcept {
    // Rounding grows or shrinks a phasor; one Newton step holds it at 1.
    const double fix = 1.5 - 0.5 * (sin_ * sin_ + cos_ * cos_);
    sin_ *= fix;
    cos_ *= fix;
    const double found = 2.0 * std::hypot(in_phase_, quadrature_);
    double pull = 0.0;
    if (found > kFollowFloor && found > kFollowShare * input_amplitude) {
        const double lead = std::atan2(quadrature_, in_phase_);
        pull = dsp::clamp(lead / (kLoopTau * dsp::kTwoPi * hz), -kMaxPull, kMaxPull);
    }
    const double w = dsp::kTwoPi * hz * (1.0 + pull) / fs_;
    step_sin_ = std::sin(w);
    step_cos_ = std::cos(w);
}

double RootTone::tick(double x) noexcept {
    const double s = sin_ * step_cos_ + cos_ * step_sin_;
    cos_ = cos_ * step_cos_ - sin_ * step_sin_;
    sin_ = s;
    // For x = A sin(phase + lead): A/2 cos(lead) and A/2 sin(lead).
    in_phase_ += detector_a_ * (x * sin_ - in_phase_);
    quadrature_ += detector_a_ * (x * cos_ - quadrature_);
    return sin_;
}

}  // namespace sonora::native::root
