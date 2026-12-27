// SPDX-License-Identifier: GPL-3.0-or-later
//
// The multiband's auto make-up: the slow gain that gives a band back the level
// its own reduction took. It is the ratio of the band's mean square before the
// reduction to the one after it, over about a second, so a band that reduces
// nothing gets exactly 0 dB, whatever its threshold and ratio.
//
// It replaces half the static curve at 0 dBFS (Giannoulis et al., 2012), which
// knew nothing of the signal: measured on a -60 dBFS tone no band compressed,
// that added 4.5 dB at the default threshold and ratio and 28 dB at -60 dB, 20:1.
#pragma once

#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/rt.h"

namespace sonora::native::multiband {

class LevelMatch {
public:
    void prepare(double sample_rate) noexcept {
        energy_ = dsp::time_constant_coeff(kEnergySeconds, sample_rate);
        gain_ = dsp::time_constant_coeff(kGainSeconds, sample_rate);
        reset();
    }
    void reset() noexcept { before_ = after_ = target_ = db_ = 0.0; }

    // One sample's power, summed over the channels, before and after the
    // reduction (the make-up left out).
    void add(double before, double after) noexcept SONORA_RT {
        before_ = energy_ * before_ + (1.0 - energy_) * before;
        after_ = energy_ * after_ + (1.0 - energy_) * after;
        db_ = gain_ * db_ + (1.0 - gain_) * target_;
    }
    // The logarithm, once a control chunk. In silence both powers fall
    // together, so the ratio, and the gain, hold.
    void update() noexcept SONORA_RT {
        if (!dsp::is_finite(before_) || !dsp::is_finite(after_)) {
            before_ = after_ = 0.0;
            return;
        }
        if (before_ < kFloor) {
            before_ = after_ = 0.0;  // never decays into denormals
            return;
        }
        target_ = std::fmin(kMaxDb, std::fmax(0.0, 10.0 * std::log10((before_ + kFloor) / (after_ + kFloor))));
    }
    double db() const noexcept { return db_; }

private:
    static constexpr double kEnergySeconds = 1.0;
    static constexpr double kGainSeconds = 0.5;
    static constexpr double kFloor = 1e-12;  // -120 dB
    static constexpr double kMaxDb = 24.0;   // the make-up knob's own top
    double energy_ = 0.0, gain_ = 0.0;
    double before_ = 0.0, after_ = 0.0, target_ = 0.0, db_ = 0.0;
};

}  // namespace sonora::native::multiband
