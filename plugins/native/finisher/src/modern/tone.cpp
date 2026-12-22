// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/tone.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher::modern {

namespace {

float sane_tilt(float tilt) noexcept {
    return std::isfinite(tilt) ? std::clamp(tilt, -kTiltMaxPercent, kTiltMaxPercent) : 0.0f;
}

}  // namespace

ToneSettings tone_settings(const ToneCurve& curve, float tilt_percent) noexcept {
    const double t = static_cast<double>(sane_tilt(tilt_percent));
    return {curve.shelf_db_per_pct * t, curve.bell_db_per_pct * t};
}

dsp::SvfCoeffs ToneStage::design(dsp::Shape shape, double hz, double q, double gain_db) const noexcept {
    dsp::SvfCoeffs c = dsp::to_svf(dsp::design_matched({shape, hz, q, gain_db}, rate_));
    // 0 dB is the identity to the bit, not to the design's rounding: the
    // poles stay (so a glide out of it is smooth) and the mix passes x only.
    if (gain_db == 0.0) c.m0 = 1.0, c.m1 = 0.0, c.m2 = 0.0;
    return c;
}

bool ToneStage::prepare(const ToneCurve& curve, double sample_rate, std::uint32_t channels) {
    built_ = false;
    curve_ = curve;
    if (!curve.present || curve.gated) return true;
    if (channels == 0 || !(sample_rate > 0.0)) return false;
    channels_ = std::min(channels, kMaxChannels);
    rate_ = sample_rate;
    ramp_ = static_cast<std::uint32_t>(std::lround(curve.smoothing_ms * 0.001 * sample_rate));
    built_ = true;
    reset();
    return true;
}

void ToneStage::reset() noexcept {
    if (!built_) return;
    shelf_.set(design(dsp::Shape::HighShelf, curve_.shelf_hz, curve_.shelf_q, 0.0));
    bell_.set(design(dsp::Shape::Peak, curve_.bell_hz, curve_.bell_q, 0.0));
    for (auto& s : shelf_state_) s.reset();
    for (auto& s : bell_state_) s.reset();
    aimed_ = 0.0f;
    asleep_ = true;
}

void ToneStage::aim(float tilt) noexcept {
    const ToneSettings s = tone_settings(curve_, tilt);
    if (asleep_) {
        // Waking: the sections stand at the identity with a clean state and
        // glide from there, so the first sample is the dry one.
        reset();
        asleep_ = false;
    }
    shelf_.ramp_to(design(dsp::Shape::HighShelf, curve_.shelf_hz, curve_.shelf_q, s.shelf_db), ramp_);
    bell_.ramp_to(design(dsp::Shape::Peak, curve_.bell_hz, curve_.bell_q, s.bell_db), ramp_);
    aimed_ = tilt;
}

void ToneStage::process(float* const* io, std::uint32_t frames, float tilt_percent) noexcept {
    if (!built_ || frames == 0) return;
    const float tilt = sane_tilt(tilt_percent);
    if (asleep_ && tilt == 0.0f) return;  // bypassed to the bit
    if (tilt != aimed_ || asleep_) aim(tilt);
    for (std::uint32_t i = 0; i < frames; ++i) {
        const dsp::SvfState::Derived& ds = shelf_.next();
        const dsp::SvfState::Derived& db = bell_.next();
        for (std::uint32_t c = 0; c < channels_; ++c) {
            // A non-finite input reads silence: one NaN would poison the state.
            const double x = std::isfinite(io[c][i]) ? static_cast<double>(io[c][i]) : 0.0;
            io[c][i] = static_cast<float>(bell_state_[c].tick(db, shelf_state_[c].tick(ds, x)));
        }
    }
    // Back at the identity and settled: sleep, so tilt 0 leaves the buffer untouched.
    if (tilt == 0.0f && !shelf_.moving() && !bell_.moving()) asleep_ = true;
}

}  // namespace sonora::finisher::modern
