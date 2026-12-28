// SPDX-License-Identifier: GPL-3.0-or-later
//
// Level matching by measurement: the slow gain that gives a processed signal
// the level its input had, so a drive or a compressor is heard for what it does
// and not for how loud it leaves the track.
//
// The target is the ratio of the two mean squares over about a second. A
// formula on the settings cannot know it: dividing a saturator by its drive
// took 9 dB off a drum track, and half the static curve at 0 dBFS (Giannoulis
// et al., 2012) added 4 to 7 dB of compressor make-up that clipped (measured,
// planning/reviews/2026-12-27-usability-*.md).
//
// The gain is bounded by the peaks too: it never carries the output's recent
// peak over the input's recent peak, on the sample itself. So matching the
// level of a track that does not clip never makes it clip. How it is kept there
// is the process's choice (Peaks): a shaper's or a compressor's whole level is
// turned down, so what it does to a hit stays; a drive ducks on the peak alone,
// since its filters stand a noise's peaks up and holding the track down by them
// took 1 to 4 dB off it.
//
// All the state is fixed-size; add() is per sample, no allocation, no branch
// that waits.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/math.h"
#include "sonora/rt.h"

namespace sonora::dsp {

class LevelMatch {
public:
    enum class Peaks : std::uint8_t { TurnDown, Duck };

    // The gain stays within [min_db, max_db].
    void prepare(double sample_rate, double min_db, double max_db, Peaks peaks = Peaks::TurnDown) noexcept {
        duck_only_ = peaks == Peaks::Duck;
        duck_back_ = 1.0 - time_constant_coeff(kDuckSeconds, sample_rate);
        energy_ = time_constant_coeff(kEnergySeconds, sample_rate);
        peak_ = time_constant_coeff(kPeakSeconds, sample_rate);
        gain_ = 1.0 - time_constant_coeff(kGainSeconds, sample_rate);
        min_ = db_to_gain(min_db);
        max_ = db_to_gain(max_db);
        first_ = kFirstSeconds * sample_rate;
        reset();
    }
    void reset() noexcept SONORA_RT {
        before_ = after_ = before_peak_ = after_peak_ = 0.0;
        target_ = g_ = duck_ = 1.0;
        heard_ = 0.0;
        left_ = 0;
    }

    // One sample of every channel: the summed squares and the largest
    // magnitude, before and after the process (this gain left out of `after`).
    // Returns the gain for this sample.
    double add(double before, double after, double before_peak, double after_peak) noexcept SONORA_RT {
        // A non-finite sample must not stay in the averages.
        if (!is_finite(before) || !is_finite(after)) return g_;
        before_peak_ = std::fmax(before_peak, peak_ * before_peak_);
        after_peak_ = std::fmax(after_peak, peak_ * after_peak_);
        // In silence the measurement holds: what is left there (a hum, a
        // denormal) says nothing about the level of the signal.
        if (before_peak_ > kFloor) {
            before_ = energy_ * before_ + (1.0 - energy_) * before;
            after_ = energy_ * after_ + (1.0 - energy_) * after;
            if (left_ == 0) {
                left_ = kEvery;
                if (after_ > kTiny * kTiny) target_ = clamp(std::sqrt(before_ / after_), min_, max_);
            }
            --left_;
            // Both averages build up from zero together, so their ratio is
            // right from the start; the gain follows it as a running mean until
            // its own time constant is the longer one. A playback that starts
            // then settles at once instead of creeping up for seconds.
            heard_ += 1.0;
            const double a = 1.0 / (first_ + heard_);
            g_ += (a > gain_ ? a : gain_) * (target_ - g_);
        } else {
            before_peak_ = after_peak_ = 0.0;
        }
        if (duck_only_) return ducked(after_peak);
        // Down at once with the peak, back up with the gain's own time.
        if (g_ * after_peak_ > before_peak_ && after_peak_ > kTiny) {
            const double bound = std::fmax(before_peak_ / after_peak_, min_);
            // The first few samples may sit on a zero crossing, where a filter's
            // phase makes any ratio of the two: it bounds those samples, but is
            // no reason to turn down what comes after them.
            if (heard_ < first_) return bound;
            g_ = bound;
        }
        return g_;
    }
    double gain() const noexcept { return g_; }

private:
    // The gain, lower only while this sample's peak would pass the input's recent
    // one and for kDuckSeconds after.
    double ducked(double after_peak) noexcept SONORA_RT {
        duck_ += duck_back_ * (1.0 - duck_);
        const double out = g_ * after_peak;
        if (out * duck_ > before_peak_ && out > kTiny) duck_ = before_peak_ / out;
        return g_ * duck_;
    }

    static constexpr double kDuckSeconds = 0.0005;
    static constexpr double kEnergySeconds = 1.0;
    static constexpr double kGainSeconds = 0.5;
    static constexpr double kPeakSeconds = 3.0;    // more than a bar of a slow song between two hits
    static constexpr double kFirstSeconds = 0.005;
    static constexpr double kFloor = 1e-4;         // -80 dBFS
    static constexpr double kTiny = 1e-9;          // what a division can take
    static constexpr std::uint32_t kEvery = 16;    // the root and the division
    double energy_ = 0.0, peak_ = 0.0, gain_ = 0.0, min_ = 1.0, max_ = 1.0, first_ = 240.0;
    double before_ = 0.0, after_ = 0.0, before_peak_ = 0.0, after_peak_ = 0.0;
    double target_ = 1.0, g_ = 1.0, heard_ = 0.0;
    double duck_ = 1.0, duck_back_ = 0.0;
    bool duck_only_ = false;
    std::uint32_t left_ = 0;
};

}  // namespace sonora::dsp
