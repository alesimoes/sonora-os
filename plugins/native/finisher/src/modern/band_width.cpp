// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/band_width.h"

#include <algorithm>
#include <cmath>

#include "sonora/finisher/modern/ramped_svf.h"

namespace sonora::finisher::modern {

namespace {

// The Linkwitz-Riley 24 dB/oct of SideCrossover (side_crossover.h).
constexpr std::uint32_t kLr4 = 3;
// Corners move per step of this many samples (the crossover's control block).
constexpr std::uint32_t kStep = 32;
constexpr double kMaxPercent = 300.0;
constexpr double kMaxMonoHz = 250.0, kMinSplitHz = 100.0, kMaxSplitHz = 2000.0;

bool at(float v, float neutral) noexcept { return !std::isfinite(v) || v == neutral; }

double percent(float v) noexcept {
    return std::isfinite(v) ? std::clamp(static_cast<double>(v), 0.0, kMaxPercent) / 100.0 : 1.0;
}

}  // namespace

bool width_neutral(const WidthAsk& ask) noexcept {
    return (!std::isfinite(ask.mono_hz) || ask.mono_hz <= kMonoOffHz) && at(ask.low_percent, kWidthNeutralPercent) &&
           at(ask.high_percent, kWidthNeutralPercent);
}

void BandWidthStage::Ramp::to(double v, std::uint32_t n) noexcept {
    if (v == target) return;  // already there or on the way: never restart a glide
    if (n == 0) {
        set(v);
        return;
    }
    target = v;
    left = n;
    inc = (v - cur) / static_cast<double>(n);
}

double BandWidthStage::Ramp::next() noexcept {
    if (left != 0) cur = --left == 0 ? target : cur + inc;
    return cur;
}

bool BandWidthStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    if (!(sample_rate > 0.0) || channels == 0) return false;
    ramp_ = s19_ramp_samples(sample_rate);
    first_.set_slope(kLr4);
    second_.set_slope(kLr4);
    reset();
    return true;
}

void BandWidthStage::reset() noexcept {
    asleep_ = true;
    first_.reset();
    second_.reset();
    for (Ramp* r : {&mono_, &low_, &high_}) r->set(1.0);
    fade_.set(0.0);
    mono_log_.set(std::log2(static_cast<double>(kMonoOffHz)));
    split_log_.set(std::log2(static_cast<double>(kWidthSplitDefaultHz)));
}

BandWidthStage::Targets BandWidthStage::targets_of(const WidthAsk& a) const noexcept {
    Targets t{};
    const bool mono = std::isfinite(a.mono_hz) && a.mono_hz > kMonoOffHz;
    const double top = kS19MaxFreqRatio * rate_;
    t.mono = mono ? 0.0 : 1.0;
    t.low = percent(a.low_percent);
    t.high = percent(a.high_percent);
    t.fade = width_neutral(a) ? 0.0 : 1.0;
    // Mono off holds the corner where it is: the band is passed whole, so
    // a glide would be inaudible work.
    t.mono_log = mono ? std::log2(std::min(std::min(static_cast<double>(a.mono_hz), kMaxMonoHz), top)) : mono_log_.target;
    const double split = std::isfinite(a.split_hz) ? a.split_hz : kWidthSplitDefaultHz;
    t.split_log = std::log2(std::min(std::clamp(split, kMinSplitHz, kMaxSplitHz), top));
    return t;
}

void BandWidthStage::wake(const Targets& t) noexcept {
    // A clean state at neutral gains and dry: the fade brings the processed
    // side in, so the first sample is the dry one. The corners start where
    // they are asked (mono off: at the bottom of its range).
    first_.reset();
    second_.reset();
    mono_log_.set(t.mono_log);
    split_log_.set(t.split_log);
    first_.set_freq(std::exp2(t.mono_log), rate_);
    second_.set_freq(std::exp2(t.split_log), rate_);
    for (Ramp* r : {&mono_, &low_, &high_}) r->set(1.0);
    fade_.set(0.0);
    asleep_ = false;
}

void BandWidthStage::aim(const Targets& t) noexcept {
    const std::uint32_t steps = std::max<std::uint32_t>(1, ramp_ / kStep);
    mono_.to(t.mono, ramp_);
    low_.to(t.low, ramp_);
    high_.to(t.high, ramp_);
    fade_.to(t.fade, ramp_);
    mono_log_.to(t.mono_log, steps);
    split_log_.to(t.split_log, steps);
}

void BandWidthStage::glide_corners() noexcept {
    if (mono_log_.left != 0) first_.set_freq(std::exp2(mono_log_.next()), rate_);
    if (split_log_.left != 0) second_.set_freq(std::exp2(split_log_.next()), rate_);
}

void BandWidthStage::run(float* l, float* r, std::uint32_t frames) noexcept {
    for (std::uint32_t i = 0; i < frames; ++i) {
        // A non-finite input reads silence: one NaN would poison the state.
        const double xl = std::isfinite(l[i]) ? static_cast<double>(l[i]) : 0.0;
        const double xr = std::isfinite(r[i]) ? static_cast<double>(r[i]) : 0.0;
        const double m = 0.5 * (xl + xr), s = 0.5 * (xl - xr);
        double lo = 0.0, hi = 0.0;
        first_.tick(s, lo, hi);
        const double x = mono_.next() * lo + hi;
        second_.tick(x, lo, hi);
        const double wet = low_.next() * lo + high_.next() * hi;
        const double side = s + fade_.next() * (wet - s);
        l[i] = static_cast<float>(m + side);
        r[i] = static_cast<float>(m - side);
    }
}

void BandWidthStage::process(float* const* io, std::uint32_t frames, const WidthAsk& ask) noexcept {
    // A mono instance has no side: never touched.
    if (channels_ < 2 || !(rate_ > 0.0) || frames == 0) return;
    if (asleep_ && width_neutral(ask)) return;  // settled neutral: untouched
    if (asleep_) {
        // Asleep the held mono corner is the bottom of the range (reset()).
        mono_log_.set(std::log2(static_cast<double>(kMonoOffHz)));
        wake(targets_of(ask));
    }
    aim(targets_of(ask));
    for (std::uint32_t at = 0; at < frames; at += kStep) {
        glide_corners();
        run(io[0] + at, io[1] + at, std::min(kStep, frames - at));
    }
    // Faded out and settled: the output is the dry side to the bit; sleep.
    if (fade_.cur == 0.0 && fade_.left == 0) asleep_ = true;
}

}  // namespace sonora::finisher::modern
