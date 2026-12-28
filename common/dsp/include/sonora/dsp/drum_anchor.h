// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where a drum hit is (ADR-0400 section 4): the one definition, used by the
// hit extractor, the WAV import and the live trigger. The sample lands on the
// played hit because both sides place the same point; two definitions would
// be a constant timing error.
//
// The point: high-pass the hit at 250 Hz, find the first sample that reaches
// 40 % of the peak, then the first local peak from there, refined to a
// fraction of a sample by a parabola. The high-pass because a kick's body
// swings slowly and its peak can be several milliseconds after the beater.
//
// The peak that sets the 40 % is the one inside a short window, not the whole
// hit's: the live side cannot wait for the rest. find_hit_anchor() reads the
// same window around the attack, so both give one answer as long as the
// window holds the attack's peak.
//
// The high-pass delays the signal a little, and the same filter runs on both
// sides, so the delay cancels.
#pragma once

#include <cmath>
#include <cstddef>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::dsp {

constexpr double kAnchorHighpassHz = 250.0;
constexpr float kAnchorCrossing = 0.4f;
// Below this (-120 dBFS) there is no hit: rounding left by the filter on a
// constant input is not one.
constexpr float kAnchorFloor = 1e-6f;
// The window around the moment a detector fires.
constexpr double kAnchorPreMs = 2.0;
constexpr double kAnchorPostMs = 4.0;

inline std::size_t anchor_pre_frames(double rate) noexcept {
    return static_cast<std::size_t>(std::ceil(kAnchorPreMs * 1e-3 * rate));
}
inline std::size_t anchor_post_frames(double rate) noexcept {
    return static_cast<std::size_t>(std::ceil(kAnchorPostMs * 1e-3 * rate));
}

struct DrumAnchor {
    bool found = false;
    double frame = 0.0;  // from the start of the buffer given
    float peak = 0.0f;   // high-passed level at the anchor, with its sign
};

// The copy the anchor is read from. Run it continuously on a live track.
class AnchorHighpass {
public:
    void prepare(double rate) noexcept {
        FilterSpec s;
        s.shape = Shape::HighPass;
        s.freq_hz = kAnchorHighpassHz;
        c_ = design_matched(s, rate);
        state_.reset();
    }
    void reset() noexcept SONORA_RT { state_.reset(); }
    // Starts as if `x` had been held for ever, so a file cut in the middle of
    // a slow wave has no step at its first sample.
    void settle(float x) noexcept SONORA_RT {
        // Steady state of the transposed direct form with the output at zero.
        state_.z2 = c_.b2 * static_cast<double>(x);
        state_.z1 = c_.b1 * static_cast<double>(x) + state_.z2;
    }
    float tick(float x) noexcept SONORA_RT { return static_cast<float>(state_.tick(c_, x)); }

private:
    BiquadCoeffs c_;
    BiquadState state_;
};

// The anchor inside one window of the high-passed copy. Not found when the
// window is empty or silent. Bounded: two passes over `frames`.
inline DrumAnchor anchor_in_window(const float* hp, std::size_t frames) noexcept SONORA_RT {
    DrumAnchor a;
    float peak = 0.0f;
    for (std::size_t i = 0; i < frames; ++i) {
        const float m = std::fabs(hp[i]);
        if (m > peak) peak = m;  // a NaN never compares greater
    }
    if (!(peak > kAnchorFloor) || !std::isfinite(peak)) return a;
    std::size_t p = 0;
    while (p < frames && !(std::fabs(hp[p]) >= kAnchorCrossing * peak)) ++p;
    if (p == frames) return a;
    while (p + 1 < frames && std::fabs(hp[p + 1]) > std::fabs(hp[p])) ++p;

    a.found = true;
    a.frame = static_cast<double>(p);
    a.peak = hp[p];
    if (p > 0 && p + 1 < frames) {
        const double l = std::fabs(hp[p - 1]), c = std::fabs(hp[p]), r = std::fabs(hp[p + 1]);
        const double bend = l - 2.0 * c + r;
        if (bend < 0.0) {
            const double shift = 0.5 * (l - r) / bend;
            if (shift >= -0.5 && shift <= 0.5) a.frame += shift;
        }
    }
    return a;
}

// The anchor of a hit that is alone in `x`. `scratch` holds `frames` floats.
// Allocates nothing, but walks the whole buffer: for control threads.
inline DrumAnchor find_hit_anchor(const float* x, std::size_t frames, double rate, float* scratch) noexcept {
    if (frames == 0 || !(rate > 0.0)) return {};
    AnchorHighpass hp;
    hp.prepare(rate);
    hp.settle(x[0]);
    float peak = 0.0f;
    for (std::size_t i = 0; i < frames; ++i) {
        scratch[i] = hp.tick(x[i]);
        const float m = std::fabs(scratch[i]);
        if (m > peak) peak = m;
    }
    if (!(peak > kAnchorFloor) || !std::isfinite(peak)) return {};
    std::size_t c = 0;
    while (c < frames && !(std::fabs(scratch[c]) >= kAnchorCrossing * peak)) ++c;
    if (c == frames) return {};
    const std::size_t pre = anchor_pre_frames(rate);
    const std::size_t lo = c > pre ? c - pre : 0;
    const std::size_t end = c + anchor_post_frames(rate);
    const std::size_t hi = end < frames ? end : frames;
    DrumAnchor a = anchor_in_window(scratch + lo, hi - lo);
    a.frame += static_cast<double>(lo);
    return a;
}

}  // namespace sonora::dsp
