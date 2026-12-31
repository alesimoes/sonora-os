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
    // `n` samples of one channel, or of two when `x1` is not null, in place.
    // Returns the largest squared envelope heard.
    double run(double* x0, double* x1, std::uint32_t n) noexcept SONORA_RT {
        switch (region_) {
            case Region::Low: return run_as<Region::Low>(x0, x1, n);
            case Region::High: return run_as<Region::High>(x0, x1, n);
            default: return run_as<Region::Band>(x0, x1, n);
        }
    }

private:
    template <Region kRegion>
    double run_as(double* x0, double* x1, std::uint32_t n) noexcept SONORA_RT {
        dsp::SvfState s0 = st_[0], s1 = st_[1];  // in registers for the run
        double most = 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            if (ramp_.moving()) ramp_.next();
            const dsp::SvfState::Derived& d = ramp_.derived();
            const double k = ramp_.current().k;
            const double e0 = tick<kRegion>(s0, d, k, x0[i]);
            most = e0 > most ? e0 : most;
            if (x1 == nullptr) continue;
            const double e1 = tick<kRegion>(s1, d, k, x1[i]);
            most = e1 > most ? e1 : most;
        }
        st_[0] = s0;
        st_[1] = s1;
        return most;
    }

    // dsp::SvfState::tick, with the three outputs kept apart: `x` becomes the
    // region's signal, its squared envelope is returned.
    template <Region kRegion>
    static double tick(dsp::SvfState& s, const dsp::SvfState::Derived& d, double k, double& x) noexcept SONORA_RT {
        const double v3 = x - s.ic2;
        const double band = d.a1 * s.ic1 + d.a2 * v3;
        const double low = s.ic2 + d.a2 * s.ic1 + d.a3 * v3;
        s.ic1 = 2.0 * band - s.ic1;
        s.ic2 = 2.0 * low - s.ic2;
        const double high = x - k * band - low;
        if (kRegion == Region::Low) {
            x = low;
            return low * low + band * band;
        }
        if (kRegion == Region::High) {
            x = high;
            return high * high + band * band;
        }
        // Negative only on the way between two steady states.
        const double quad = -low * high;
        x = k * band;
        return k * k * (band * band + (quad > 0.0 ? quad : 0.0));
    }

    Region region_ = Region::Band;
    dsp::SvfRamp ramp_;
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

// What an editor draws against the band's threshold: the level the detector
// compares with it, the loudest since the last reading. Up at once, down no
// faster than kFallDbPerS: the editor reads some 30 times a second, and a hit
// between two of its readings must still be seen.
class LevelMeter {
public:
    static constexpr double kFloorDb = -120.0;
    static constexpr double kFallDbPerS = 60.0;

    void reset() noexcept SONORA_RT {
        peak2_ = 0.0;
        db_ = kFloorDb;
    }
    void hear(double env2) noexcept SONORA_RT { peak2_ = env2 > peak2_ ? env2 : peak2_; }
    // `seconds` of signal since the last reading.
    double read(double seconds) noexcept SONORA_RT {
        const double now = 0.5 * dsp::gain_to_db(peak2_, 2.0 * kFloorDb);
        const double fallen = db_ - kFallDbPerS * seconds;
        peak2_ = 0.0;
        db_ = now > fallen ? now : fallen;
        return db_;
    }

private:
    double peak2_ = 0.0;
    double db_ = kFloorDb;
};

}  // namespace sonora::native::eqdsp
