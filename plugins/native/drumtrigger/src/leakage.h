// SPDX-License-Identifier: GPL-3.0-or-later
//
// Is this hit the drum, or another one heard through its microphone (plan
// dsp.drum_trigger 5.3)? The first milliseconds of what came in are compared
// with the same milliseconds of the kit's own sample: how the energy splits
// between low, mid and high, and how soon the peak comes. Ten milliseconds
// are half a cycle at 50 Hz, so this does not tell a kick from a floor tom, nor one tom from the next;
// the key input's Veto is for that.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::dt {

constexpr int kBands = 3;
// The longest stretch compared.
constexpr double kShapeSeconds = 0.012;

class BandSplit {
public:
    void prepare(double rate) noexcept {
        low_ = design(dsp::Shape::LowPass, 200.0, rate);
        mid_hp_ = design(dsp::Shape::HighPass, 200.0, rate);
        mid_lp_ = design(dsp::Shape::LowPass, 2000.0, rate);
        high_ = design(dsp::Shape::HighPass, 2000.0, rate);
        reset();
    }
    void reset() noexcept SONORA_RT {
        for (auto& s : state_) s.reset();
    }
    void tick(float x, float out[kBands]) noexcept SONORA_RT {
        out[0] = static_cast<float>(state_[0].tick(low_, x));
        out[1] = static_cast<float>(state_[2].tick(mid_lp_, state_[1].tick(mid_hp_, x)));
        out[2] = static_cast<float>(state_[3].tick(high_, x));
    }

private:
    static dsp::BiquadCoeffs design(dsp::Shape shape, double hz, double rate) noexcept {
        dsp::FilterSpec s;
        s.shape = shape;
        s.freq_hz = hz;
        return dsp::design_matched(s, rate);
    }
    dsp::BiquadCoeffs low_, mid_hp_, mid_lp_, high_;
    dsp::BiquadState state_[4];
};

struct Shape3 {
    float share[kBands] = {0.0f, 0.0f, 0.0f};  // of the energy; sums to 1
    float peak_frame = 0.0f;                   // from the window's start
};

// A sample's shape for every window length up to kShapeSeconds, made once
// when the kit is taken, so the audio thread only looks it up.
class SampleShape {
public:
    // Not real-time.
    void build(const float* x, std::size_t frames, double rate, double seconds = kShapeSeconds) {
        const std::size_t n = static_cast<std::size_t>(std::ceil(seconds * rate)) + 1;
        cum_.assign(n * kBands, 0.0f);
        peak_.assign(n, 0.0f);
        BandSplit split;
        split.prepare(rate);
        float sum[kBands] = {0.0f, 0.0f, 0.0f};
        float best = 0.0f, at = 0.0f;
        for (std::size_t i = 0; i < n; ++i) {
            const float v = i < frames ? x[i] : 0.0f;
            float band[kBands];
            split.tick(v, band);
            for (int b = 0; b < kBands; ++b) {
                sum[b] += band[b] * band[b];
                cum_[i * kBands + static_cast<std::size_t>(b)] = sum[b];
            }
            if (std::fabs(v) > best) {
                best = std::fabs(v);
                at = static_cast<float>(i);
            }
            peak_[i] = at;
        }
    }
    // The shape of the first `frames` frames.
    Shape3 window(std::size_t frames) const noexcept SONORA_RT {
        Shape3 s;
        if (peak_.empty() || frames == 0) return s;
        const std::size_t i = (frames < peak_.size() ? frames : peak_.size()) - 1;
        const float* c = &cum_[i * kBands];
        const float total = c[0] + c[1] + c[2];
        if (total > 0.0f) {
            for (int b = 0; b < kBands; ++b) s.share[b] = c[b] / total;
        }
        s.peak_frame = peak_[i];
        return s;
    }

private:
    std::vector<float> cum_;   // [frame][band]
    std::vector<float> peak_;  // where the peak so far is
};

// 0 the same, 1 nothing in common. Mostly the balance; the peak's place
// counts a little, in units of 4 ms.
inline float unlikeness(const Shape3& a, const Shape3& b, double rate) noexcept SONORA_RT {
    float balance = 0.0f;
    for (int i = 0; i < kBands; ++i) balance += std::fabs(a.share[i] - b.share[i]);
    balance *= 0.5f;
    float rise = static_cast<float>(std::fabs(a.peak_frame - b.peak_frame) / (0.004 * rate));
    if (rise > 1.0f) rise = 1.0f;
    return 0.8f * balance + 0.2f * rise;
}

// `reject` in percent. At 0 nothing is refused.
inline bool too_unlike(float unlikeness_0_1, float reject) noexcept SONORA_RT {
    return reject > 0.0f && unlikeness_0_1 > 1.0f - 0.009f * reject;
}

}  // namespace sonora::native::dt
