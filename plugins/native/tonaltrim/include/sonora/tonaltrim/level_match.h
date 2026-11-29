// SPDX-License-Identifier: GPL-3.0-or-later
//
// The level-matching gain of Tonal Trim's A/B (ADR-0333): the ratio of the
// dry and the wet signal's mean powers over a 3 s window, as a gain on the
// wet path. A 3 s one-pole mean per path, updated sample by sample, and the
// gain is recomputed on an absolute 64-sample grid and glided one-pole, so
// the result depends on the sample stream and never on the host's block.
// Mean power rather than K-weighting: the trim moves a few dB of spectral
// shape under a gentle ceiling, where the two are expected to agree to a
// fraction of a dB (not measured against BS.1770 here).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sonora/rt.h"

namespace sonora::native {

class LevelMatch {
public:
    // max_gain: the widest correction either way (linear). Tonal Trim moves
    // at most 3 dB per band, so 4 dB keeps a fault from being amplified; a
    // processor that also changes the dynamics passes its own bound.
    void prepare(double rate, double max_gain = kDefaultMaxGain) noexcept {
        max_gain_ = max_gain > 1.0 ? max_gain : kDefaultMaxGain;
        mean_coef_ = 1.0 - std::exp(-1.0 / (kMeanSeconds * rate));
        glide_coef_ = 1.0 - std::exp(-1.0 / (kGlideSeconds * rate));
        reset();
    }
    void reset() noexcept SONORA_RT {
        p_dry_ = p_wet_ = 0.0;
        target_ = gain_ = 1.0;
        tick_ = 0;
    }

    // One frame's mean-square (over channels) of each path in; the smoothed
    // gain for this frame of the wet path out.
    double next(double dry_ms, double wet_ms) noexcept SONORA_RT {
        p_dry_ += mean_coef_ * (dry_ms - p_dry_);
        p_wet_ += mean_coef_ * (wet_ms - p_wet_);
        if ((++tick_ & (kGrid - 1)) == 0) {
            target_ = 1.0;
            if (p_wet_ > kFloor && p_dry_ > kFloor) {
                const double r = std::sqrt(p_dry_ / p_wet_);
                target_ = std::min(max_gain_, std::max(1.0 / max_gain_, r));
            }
        }
        gain_ += glide_coef_ * (target_ - gain_);
        return gain_;
    }
    double gain() const noexcept { return gain_; }

private:
    static constexpr double kMeanSeconds = 3.0;
    static constexpr double kGlideSeconds = 0.05;
    static constexpr std::uint32_t kGrid = 64;
    // -100 dB re full scale: under it a ratio of two near-zero powers is noise.
    static constexpr double kFloor = 1e-10;
    static constexpr double kDefaultMaxGain = 1.5849;  // 4 dB
    double max_gain_ = kDefaultMaxGain;
    double mean_coef_ = 0.0, glide_coef_ = 0.0;
    double p_dry_ = 0.0, p_wet_ = 0.0;
    double target_ = 1.0, gain_ = 1.0;
    std::uint32_t tick_ = 0;
};

}  // namespace sonora::native
