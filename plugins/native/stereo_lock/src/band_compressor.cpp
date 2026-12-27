// SPDX-License-Identifier: GPL-3.0-or-later
#include "band_compressor.h"

#include "sonora/dsp/dynamics.h"

namespace sonora::native::stereo_lock {

namespace {
constexpr double kLn10Over20 = 0.11512925464970228;
constexpr double kKneeDb = 6.0;
constexpr double kFadeSeconds = 0.010;
// The peak is held over one to two of these windows: a half cycle of 40 Hz,
// so the reading of a low tone does not follow its own waveform.
constexpr double kHoldSeconds = 0.0125;
constexpr double kSilence = 1e-6;  // -120 dBFS
constexpr double kSnapDb = 1e-6;

std::uint32_t samples(double seconds, double rate) noexcept {
    const double n = std::floor(seconds * rate + 0.5);
    return n < 1.0 ? 1u : static_cast<std::uint32_t>(n);
}
}  // namespace

void BandCompressor::prepare(double sample_rate) noexcept {
    fade_samples_ = static_cast<double>(samples(kFadeSeconds, sample_rate));
    window_ = samples(kHoldSeconds, sample_rate);
    reset();
}

void BandCompressor::reset() noexcept {
    mid_ = Part{};
    side_ = Part{};
    window_left_ = window_;
    inv_frames_ = 1.0;
    idle_ = true;
}

void BandCompressor::step(Part& p, bool on, double level, const CompSettings& s, double fade_step) noexcept {
    p.fade += on ? fade_step : -fade_step;
    if (p.fade > 1.0) p.fade = 1.0;
    if (p.fade < 0.0) p.fade = 0.0;
    double want = 0.0;
    if (level > kSilence) {
        const double x = 20.0 * std::log10(level);
        want = x - dsp::compressor_curve_db(x, s.threshold_db, s.ratio, kKneeDb);
    }
    p.gr_db += (want > p.gr_db ? s.ballistics.attack : s.ballistics.release) * (want - p.gr_db);
    if (want == 0.0 && p.gr_db < kSnapDb) p.gr_db = 0.0;
    p.from = p.to;
    const double gain_db = p.weight() * (s.makeup_db - p.gr_db);
    p.to = gain_db == 0.0 ? 0.0 : std::exp(gain_db * kLn10Over20) - 1.0;
}

void BandCompressor::update(const CompSettings& s, std::uint32_t frames) noexcept {
    if (!s.mid && !s.side && idle_) return;
    const double fade_step = static_cast<double>(frames) / fade_samples_;
    double mid = mid_.level(), side = side_.level();
    if (s.mid && s.side) mid = side = mid > side ? mid : side;  // linked
    step(mid_, s.mid, mid, s, fade_step);
    step(side_, s.side, side, s, fade_step);
    if (window_left_ <= frames) {
        mid_.turn_window();
        side_.turn_window();
        window_left_ = window_;
    } else {
        window_left_ -= frames;
    }
    inv_frames_ = 1.0 / static_cast<double>(frames == 0 ? 1 : frames);
    idle_ = !s.mid && !s.side && mid_.silent() && side_.silent();
    if (idle_) reset();
}

}  // namespace sonora::native::stereo_lock
