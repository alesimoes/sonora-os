// SPDX-License-Identifier: GPL-3.0-or-later
//
// One rotor of a rotating speaker and what three microphones hear of it.
//
// The source turns on a circle of radius r and the microphone is far compared
// with r, so its path is d - r cos(theta - phi): a delay that follows the
// cosine of the angle between source and microphone, whose rate of change is
// the Doppler shift (J. O. Smith, S. Serafin, J. Abel, D. Berners, "Doppler
// simulation" of a rotating speaker, DAFx-02; J. Herrera, C. Hanson,
// J. S. Abel, "Discrete time emulation" of one, AES 127th Convention, 2009).
// The same angle sets the level (the mouth faces the microphone or away) and,
// for the horn, the top: a one-pole low-pass mixed in as it turns away. The
// delay is read with third-order Lagrange interpolation (delay_line.h).
//
// The motor approaches its target speed exponentially, faster up than down:
// a rotor spins up under drive and coasts down on its bearings.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/math.h"
#include "sonora/rt.h"

namespace sonora::native::rotary_model {

struct RotorSpec {
    double slow_rpm, fast_rpm;
    double up_s, down_s;  // motor time constants at Ramp 100 %
    double radius_m;      // effective radius of the moving source
    double am_depth;      // level lost facing away, at the closest distance
    double shade;         // how much of the low-pass is heard facing away
    double direction;     // +1 or -1
    double start;         // angle at reset, cycles
};

// Speeds: the published chorale and tremolo figures (about 48 and 400 rpm the
// horn, 40 and 340 the drum). Radii, depths and time constants are ours,
// chosen to published descriptions (a horn that reaches speed in about a
// second, a drum that takes several) and not measured on a cabinet.
constexpr RotorSpec kHorn = {48.0, 400.0, 0.35, 0.55, 0.18, 0.6, 0.7, 1.0, 0.0};
constexpr RotorSpec kDrum = {40.0, 340.0, 1.8, 2.2, 0.07, 0.35, 0.0, -1.0, 0.25};

constexpr double kSoundSpeed = 343.0;
constexpr double kBaseDelay = 2.0;  // samples; Lagrange needs at least 1
constexpr double kShadeHz = 4000.0;

class Rotor {
public:
    struct Mics {
        double centre, side;  // the front microphone, and (left - right) / 2
    };

    // Allocates: prepare() only.
    void prepare(double sample_rate, const RotorSpec& spec) {
        spec_ = spec;
        rate_ = sample_rate;
        radius_samples_ = spec.radius_m / kSoundSpeed * sample_rate;
        line_.prepare(static_cast<std::uint32_t>(std::ceil(kBaseDelay + 2.0 * radius_samples_)) + 1);
        shade_k_ = 1.0 - std::exp(-dsp::kTwoPi * kShadeHz / sample_rate);
        set_ramp(1.0);
    }
    void reset(int speed) noexcept SONORA_RT {
        line_.reset();
        for (double& v : lp_) v = 0.0;
        angle_ = spec_.start;
        snap(speed);
    }
    void snap(int speed) noexcept SONORA_RT { rps_ = target(speed); }
    void set_ramp(double scale) noexcept SONORA_RT {
        if (scale == ramp_ || rate_ <= 0.0) return;
        ramp_ = scale;
        up_k_ = 1.0 - std::exp(-1.0 / (spec_.up_s * scale * rate_));
        down_k_ = 1.0 - std::exp(-1.0 / (spec_.down_s * scale * rate_));
    }
    // A change of sample rate must recompute the motor even at the same Ramp.
    void invalidate_ramp() noexcept { ramp_ = 0.0; }
    double rpm() const noexcept { return rps_ * 60.0; }

    // `depth` 0..1 scales the level and top changes (microphone distance).
    Mics process(double x, int speed, double depth) noexcept SONORA_RT {
        const double want = target(speed);
        rps_ += (want - rps_) * (want > rps_ ? up_k_ : down_k_);
        if (std::fabs(want - rps_) < 1e-6) rps_ = want;
        angle_ += spec_.direction * rps_ / rate_;
        angle_ -= std::floor(angle_);
        const double c = std::cos(dsp::kTwoPi * angle_);
        const double s = std::sin(dsp::kTwoPi * angle_);
        line_.push(static_cast<float>(x));
        const double centre = mic(0, c, depth);
        const double plus = mic(1, s, depth);
        const double minus = mic(2, -s, depth);
        return {centre, 0.5 * (plus - minus)};
    }

private:
    double target(int speed) const noexcept {
        if (speed == 0) return spec_.slow_rpm / 60.0;
        if (speed == 1) return spec_.fast_rpm / 60.0;
        return 0.0;
    }
    // `facing` is cos of the angle between source and microphone.
    double mic(int m, double facing, double depth) noexcept SONORA_RT {
        const double away = 0.5 * (1.0 - facing);
        const double delay = kBaseDelay + radius_samples_ * (1.0 - facing);
        double y = line_.read_lagrange3(delay);
        lp_[m] += shade_k_ * (y - lp_[m]);
        y += spec_.shade * depth * away * (lp_[m] - y);
        return y * (1.0 - spec_.am_depth * depth * away);
    }

    RotorSpec spec_ = kHorn;
    dsp::DelayLine line_;
    double rate_ = 0.0;
    double radius_samples_ = 0.0;
    double shade_k_ = 0.0;
    double up_k_ = 0.0, down_k_ = 0.0, ramp_ = 0.0;
    double rps_ = 0.0;
    double angle_ = 0.0;
    double lp_[3] = {0.0, 0.0, 0.0};
};

}  // namespace sonora::native::rotary_model
