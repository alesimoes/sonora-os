// SPDX-License-Identifier: GPL-3.0-or-later
//
// The region of the spectrum a band works on (ADR-0396), taken from the EQ's
// input: what Listen plays and what a dynamic band's detector hears, so the
// operator hears what the band reacts to. A bell or notch has the band-pass
// at its frequency and Q; a low shelf and the high-pass have what lies below
// their frequency, a high shelf and the low-pass what lies above it (12
// dB/oct, Butterworth).
//
// One trapezoidal SVF gives both. Its low-, band- and high-pass outputs are
// 90 degrees apart, so for a sine the squared output plus the squared
// quadrature is a constant: with L = low, B = band and H = high, B = jW L and
// H = jW B, hence -L H = |B|^2 in quadrature with B, at every frequency. A
// detector that reads it needs no rectifier smoothing, so a fast attack on a
// low note does not modulate the gain at twice the note.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/math.h"
#include "sonora/native/eq.h"
#include "sonora/rt.h"

namespace sonora::native::eqdsp {

enum class Region : std::uint8_t { Band, Low, High };

inline Region region_of(int type) noexcept {
    return type == eq::kTypeLowShelf ? Region::Low : type == eq::kTypeHighShelf ? Region::High : Region::Band;
}

class RegionFilter {
public:
    struct Sample {
        double out;   // the region's signal
        double env2;  // its squared envelope
    };

    // `ramp` samples to get there; 0 jumps.
    void tune(Region region, double freq_hz, double q, double rate, std::uint32_t ramp) noexcept SONORA_RT {
        region_ = region;
        dsp::SvfCoeffs c;
        c.g = std::tan(dsp::kPi * dsp::clamp(freq_hz, 1.0, dsp::kMaxFreqRatio * rate) / rate);
        c.k = region == Region::Band ? 1.0 / dsp::clamp(q, 0.1, 18.0) : 1.4142135623730951;
        ramp_.ramp_to(c, ramp);
    }
    void reset() noexcept SONORA_RT {
        for (auto& s : st_) s.reset();
    }
    // Once per sample, then tick() for each channel.
    void advance() noexcept SONORA_RT { d_ = ramp_.next(); }

    // dsp::SvfState::tick, with the three outputs kept apart.
    Sample tick(int channel, double x) noexcept SONORA_RT {
        dsp::SvfState& s = st_[channel];
        const double k = ramp_.current().k;
        const double v3 = x - s.ic2;
        const double band = d_.a1 * s.ic1 + d_.a2 * v3;
        const double low = s.ic2 + d_.a2 * s.ic1 + d_.a3 * v3;
        s.ic1 = 2.0 * band - s.ic1;
        s.ic2 = 2.0 * low - s.ic2;
        const double high = x - k * band - low;
        if (region_ == Region::Low) return {low, low * low + band * band};
        if (region_ == Region::High) return {high, high * high + band * band};
        // Negative only on the way between two steady states.
        const double quad = -low * high;
        return {k * band, k * k * (band * band + (quad > 0.0 ? quad : 0.0))};
    }

private:
    Region region_ = Region::Band;
    dsp::SvfRamp ramp_;
    dsp::SvfState::Derived d_;
    dsp::SvfState st_[2];
};

// How far a dynamic band stands from its set gain, as a share of its range:
// 1 dB for every dB over the threshold (6 dB soft knee) until the range is
// reached. Smoothing the share, not the level, makes attack and release the
// 63 % times of the gain whatever the threshold and the range
// (common/dsp/dynamics.h, after Giannoulis, Massberg and Reiss 2012).
class BandDetector {
public:
    static constexpr double kKneeDb = 6.0;

    void set_times(double attack_ms, double release_ms, double update_rate) noexcept SONORA_RT {
        share_.set_times(attack_ms * 1e-3, release_ms * 1e-3, update_rate);
    }
    void reset() noexcept SONORA_RT {
        share_.reset();
        peak2_ = 0.0;
    }
    void hear(double env2) noexcept SONORA_RT { peak2_ = env2 > peak2_ ? env2 : peak2_; }
    // The end of a control period: the gain offset in dB for the next one.
    double update(double threshold_db, double range_db) noexcept SONORA_RT {
        const double level = 0.5 * dsp::gain_to_db(peak2_, -400.0);
        peak2_ = 0.0;
        // A limiter's curve: the ratio is only there to be out of the way.
        const double over = level - dsp::compressor_curve_db(level, threshold_db, 1e9, kKneeDb);
        const double span = std::fabs(range_db);
        const double share = share_.process(span > 0.0 ? dsp::clamp(over / span, 0.0, 1.0) : 0.0);
        return range_db * share;
    }

private:
    dsp::BranchingSmoother share_;
    double peak2_ = 0.0;
};

}  // namespace sonora::native::eqdsp
