// SPDX-License-Identifier: GPL-3.0-or-later
#include "root_core.h"

#include <cmath>

#include "root_band.h"
#include "sonora/native/root.h"

namespace sonora::native::root {

namespace {
// The owner's listening test chose 25 ms for the gain with 12 ms for the
// pitch (ADR-0413 section 5): one knob keeps the two in that proportion.
constexpr double kPitchOfGlide = 12.0 / 25.0;
// Under this the gate is shut: the output is then the input, bit for bit.
constexpr double kShut = 1e-6;
// Over two periods of the lowest notes, or a pulse-like wave reads 2 dB loud.
constexpr double kLevelMean = 0.030;
constexpr double kLevelFall = 0.080;
constexpr double kTailFade = 0.020;
}  // namespace

void RootCore::prepare(double fs) noexcept {
    fs_ = fs;
    tone_.prepare(fs);
    tail_.prepare(fs);
    mean_a_ = 1.0 - dsp::time_constant_coeff(kLevelMean, fs);
    power_fall_ = dsp::time_constant_coeff(kLevelFall, fs);
    tail_step_ = 1.0 / (kTailFade * fs);
    reset();
}

void RootCore::reset() noexcept {
    target_ = hz_ = 0.0;
    gate1_ = gate_ = 0.0;
    for (dsp::SvfState& s : state_) s.reset();
    tone_.reset();
    tail_.reset();
    tail_mix_ = 0.0;
    mean_ = power_ = 0.0;
}

void RootCore::control(double note_hz, const CoreSettings& s, std::uint32_t frames) noexcept {
    target_ = note_hz >= kLowestNoteHz ? note_hz : 0.0;
    // Out of silence the note starts where it is; there is nothing to glide from.
    const bool fresh = target_ > 0.0 && gate_ == 0.0;
    const double before = hz_;
    if (fresh) {
        hz_ = target_;
        for (dsp::SvfState& c : state_) c.reset();
    } else if (target_ > 0.0) {
        const double tau = kPitchOfGlide * s.glide_s;
        hz_ += (1.0 - std::exp(-static_cast<double>(frames) / (tau * fs_))) * (target_ - hz_);
    }
    if (hz_ > 0.0) {
        if (fresh) band_.set(band_pass(hz_, s.focus, fs_));
        else if (hz_ != before || s.focus != settings_.focus) band_.ramp_to(band_pass(hz_, s.focus, fs_), frames);
        if (s.generate) tone_.control(hz_, std::sqrt(2.0 * power_));
    }
    // Two poles of half the time each.
    gate_a_ = 1.0 - dsp::time_constant_coeff(0.5 * s.glide_s, fs_);
    tail_.control(target_, s.tail_s, frames);
    settings_ = s;
}

double RootCore::opened() noexcept {
    const double want = target_ > 0.0 ? 1.0 : 0.0;
    gate1_ += gate_a_ * (want - gate1_);
    gate_ += gate_a_ * (gate1_ - gate_);
    if (want == 0.0 && gate_ < kShut && gate1_ < kShut) gate1_ = gate_ = 0.0;
    return gate_;
}

void RootCore::tick(const double* x, std::uint32_t channels, double gain, double* added) noexcept {
    const double mid = channels > 1 ? 0.5 * (x[0] + x[1]) : x[0];
    mean_ += mean_a_ * (mid * mid - mean_);
    power_ = std::fmax(mean_, power_ * power_fall_);

    const double gate = opened();
    double sum = 0.0;  // its middle, which feeds the tail
    if (gate == 0.0) {
        for (std::uint32_t c = 0; c < channels; ++c) added[c] = 0.0;
    } else if (settings_.generate) {
        // As loud as a sine carrying the input's own power, then Level.
        const double y = tone_.tick(mid) * gain * std::sqrt(2.0 * power_) * gate;
        for (std::uint32_t c = 0; c < channels; ++c) added[c] = y;
        sum = y;
    } else {
        const dsp::SvfState::Derived& d = band_.next();
        for (std::uint32_t c = 0; c < channels; ++c) {
            added[c] = state_[c].tick(d, x[c]) * gain * gate;
            sum += added[c] / static_cast<double>(channels);
        }
    }

    const double share = settings_.tail_s > 0.0 ? settings_.tail_share : 0.0;
    tail_mix_ = tail_mix_ < share ? std::fmin(share, tail_mix_ + tail_step_) : std::fmax(share, tail_mix_ - tail_step_);
    const double ring = tail_.tick(sum);
    if (tail_mix_ == 0.0) return;
    // On a held note the ring equals `sum`: a tail does not make it louder.
    for (std::uint32_t c = 0; c < channels; ++c) added[c] += tail_mix_ * (ring - sum);
}

}  // namespace sonora::native::root
