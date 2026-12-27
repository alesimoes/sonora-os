// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice_input.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::amp {

namespace {
// Opens inside a pick's attack, stays through the gaps of a palm-muted
// riff, and closes slower than a string dies.
constexpr double kOpenSeconds = 0.0005;
constexpr double kHoldSeconds = 0.040;
constexpr double kCloseSeconds = 0.060;
// The detector rides over the period of a low string (12 ms at 82 Hz).
constexpr double kDetectorFallSeconds = 0.015;
constexpr double kHysteresis = 0.5;  // closes 6 dB under where it opens
}  // namespace

void VoiceInput::prepare(double sample_rate) noexcept {
    rate_ = sample_rate;
    rise_ = 1.0 - dsp::time_constant_coeff(kOpenSeconds, rate_);
    fall_ = 1.0 - dsp::time_constant_coeff(kCloseSeconds, rate_);
    env_fall_ = dsp::time_constant_coeff(kDetectorFallSeconds, rate_);
    hold_ = static_cast<std::uint32_t>(std::lround(kHoldSeconds * rate_));
    tight_hz_ = 0.0;
    reset();
}

void VoiceInput::reset() noexcept SONORA_RT {
    for (auto& s : state_) s.reset();
    env_ = 0.0;
    open_ = false;
    held_ = 0;
    gain_ = gate_on_ ? 0.0 : 1.0;
}

void VoiceInput::set(double gate_db, double tight_hz, std::uint32_t samples) noexcept SONORA_RT {
    gate_on_ = gate_db > kGateOffDb + 0.05;
    open_at_ = dsp::db_to_gain(gate_db);
    if (tight_hz == tight_hz_) return;
    tight_hz_ = tight_hz;
    const dsp::FilterSpec spec = {dsp::Shape::HighPass, tight_hz, 0.7071067811865476, 0.0};
    tight_.ramp_to(dsp::to_svf(dsp::design_matched(spec, rate_)), samples);
}

double VoiceInput::gate_gain(double level) noexcept SONORA_RT {
    env_ = level > env_ ? level : level + env_fall_ * (env_ - level);
    if (env_ >= open_at_) {
        open_ = true;
        held_ = hold_;
    } else if (env_ >= open_at_ * kHysteresis) {
        if (open_) held_ = hold_;
    } else if (held_ > 0) {
        --held_;
    } else {
        open_ = false;
    }
    const double target = open_ || !gate_on_ ? 1.0 : 0.0;
    gain_ += (target > gain_ ? rise_ : fall_) * (target - gain_);
    return gain_;
}

void VoiceInput::process(float* const* io, std::uint32_t channels, std::uint32_t frames) noexcept SONORA_RT {
    for (std::uint32_t i = 0; i < frames; ++i) {
        double level = 0.0;
        for (std::uint32_t c = 0; c < channels; ++c) level = std::fmax(level, std::fabs(static_cast<double>(io[c][i])));
        const double g = gate_gain(level);
        const auto& d = tight_.next();
        for (std::uint32_t c = 0; c < channels; ++c) {
            io[c][i] = static_cast<float>(state_[c].tick(d, io[c][i] * g));
        }
    }
}

}  // namespace sonora::native::amp
