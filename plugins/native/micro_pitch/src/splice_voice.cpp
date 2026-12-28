// SPDX-License-Identifier: GPL-3.0-or-later
#include "splice_voice.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::micro_pitch {

void SpliceVoice::prepare(double sample_rate) {
    const double ms = sample_rate * 1e-3;
    // The lags and the compared samples are thinned to about 24 kHz, which
    // keeps the cost a sample the same at every rate.
    stride_ = std::max(1, static_cast<std::int32_t>(std::lround(sample_rate / 24000.0)));
    window_ = kWindowMs * ms;
    compare_ = static_cast<std::int32_t>(kCompareMs * ms) / stride_;
    min_jump_ = static_cast<std::int32_t>(kMinJumpMs * ms);
    coarse_ = static_cast<std::int32_t>((kMaxJumpMs - kMinJumpMs) * ms) / stride_;
    search_len_ = coarse_ + 2 * (stride_ - 1);  // then the lags beside the best
    fade_.resize(static_cast<std::size_t>(kFadeMs * ms));
    for (std::size_t i = 0; i < fade_.size(); ++i) {
        fade_[i] = static_cast<float>(0.5 - 0.5 * std::cos(0.5 * dsp::kTwoPi * (i + 1) / fade_.size()));
    }
    reset();
}

void SpliceVoice::reset() noexcept {
    x_ = x_old_ = 0.5 * window_;
    step_ = -1;
    fading_ = false;
    fade_pos_ = 0;
}

void SpliceVoice::start_search(double base, bool up) noexcept {
    up_ = up;
    step_ = 0;
    ref_ = static_cast<std::int32_t>(base + x_);
    best_ = -2.0f;
    // What a signal with nothing to match (silence) takes.
    best_jump_ = min_jump_ + coarse_ / 2 * stride_;
}

// Normalised correlation of the waveform at the old read with the one `jump`
// samples older (shifting up) or newer (down). `step_` samples have been
// pushed since the search started, so both reads move back by that much.
float SpliceVoice::score(const dsp::DelayLine& line, std::int32_t jump) const noexcept {
    const std::int32_t ref = ref_ + step_;
    const std::int32_t cand = ref + (up_ ? jump : -jump);
    float c = 0.0f, ea = 0.0f, eb = 0.0f;
    for (std::int32_t k = 0; k < compare_; ++k) {
        const float a = line.read(static_cast<std::uint32_t>(ref + k * stride_));
        const float b = line.read(static_cast<std::uint32_t>(cand + k * stride_));
        c += a * b;
        ea += a * a;
        eb += b * b;
    }
    const float e = std::sqrt(ea * eb);
    return e > 1e-12f ? c / e : -2.0f;
}

void SpliceVoice::search_step(const dsp::DelayLine& line) noexcept {
    std::int32_t jump;
    if (step_ < coarse_) {
        jump = min_jump_ + step_ * stride_;
    } else {
        if (step_ == coarse_) centre_ = best_jump_;
        const std::int32_t k = step_ - coarse_;  // -1, +1, -2, +2, ...
        jump = centre_ + ((k & 1) ? 1 : -1) * (k / 2 + 1);
    }
    const float s = score(line, jump);
    if (s > best_) {
        best_ = s;
        best_jump_ = jump;
    }
    if (++step_ < search_len_) return;
    step_ = -1;
    x_old_ = x_;
    x_ += up_ ? best_jump_ : -best_jump_;
    rho_ = std::min(1.0f, std::max(0.0f, best_));
    fade_pos_ = 0;
    fading_ = true;
}

float SpliceVoice::process(const dsp::DelayLine& line, double base, double ratio) noexcept {
    const double dx = 1.0 - ratio;
    // Room for the search and the fade to finish before x leaves the window.
    const double travel = std::fabs(dx) * (search_len_ + static_cast<double>(fade_.size()));
    if (step_ < 0 && !fading_) {
        if (dx < 0.0 && x_ <= travel + 1.0) start_search(base, true);
        else if (dx > 0.0 && x_ >= window_) start_search(base, false);
    }
    if (step_ >= 0) search_step(line);

    const double top = window_ + travel + 1.0;
    float y = line.read_lagrange3(base + x_);
    if (fading_) {
        const float in = fade_[fade_pos_];
        const float out = 1.0f - in;
        const float norm = 1.0f / std::sqrt(in * in + out * out + 2.0f * in * out * rho_);
        y = norm * (in * y + out * line.read_lagrange3(base + x_old_));
        x_old_ = std::min(top, std::max(0.0, x_old_ + dx));
        if (++fade_pos_ >= fade_.size()) fading_ = false;
    }
    x_ = std::min(top, std::max(0.0, x_ + dx));
    return y;
}

}  // namespace sonora::native::micro_pitch
