// SPDX-License-Identifier: GPL-3.0-or-later
#include "dynamics_section.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::channel {

namespace {
// The gate's envelope falls in 10 ms, as AS Gate's does, so a low note does
// not chatter it at each zero crossing.
constexpr double kFollowerFallS = 0.010;
}

void ReductionSmoother::set(double attack_s, double release_s, bool linear, double sample_rate) noexcept {
    attack_ = dsp::time_constant_coeff(attack_s, sample_rate);
    release_ = dsp::time_constant_coeff(release_s / kReleaseTausTo90, sample_rate);
    step_ = kLinearReleaseDb / (release_s * sample_rate);
    linear_ = linear;
}

double ReductionSmoother::process(double x) noexcept {
    if (x > y_) y_ = attack_ * y_ + (1.0 - attack_) * x;
    else if (linear_) y_ = std::fmax(x, y_ - step_);
    else y_ = release_ * y_ + (1.0 - release_) * x;
    return y_;
}

void DynamicsSection::prepare(double sample_rate) noexcept {
    rate_ = sample_rate;
    for (auto& e : env_) e.set_release(kFollowerFallS, sample_rate);
}

void DynamicsSection::reset(double gate_range_db) noexcept {
    for (std::uint32_t c = 0; c < kMaxCh; ++c) {
        comp_[c].reset();
        env_[c].reset();
        // Closed, as a gate is before the first note.
        gate_[c].reset(gate_range_db);
        open_[c] = false;
        hold_left_[c] = 0.0;
    }
    comp_db_ = gate_db_ = 0.0;
}

void DynamicsSection::set_comp_times(bool fast, double release_s, bool linear) noexcept {
    for (auto& c : comp_) c.set(fast ? kAttackFastS : kAttackSlowS, release_s, linear, rate_);
}

void DynamicsSection::set_gate_times(bool fast, double release_s) noexcept {
    // Attenuation rising is the gate closing: the release time comes first.
    for (auto& g : gate_) g.set_times(release_s / kReleaseTausTo90, fast ? kGateAttackFastS : kGateAttackSlowS, rate_);
}

double DynamicsSection::gate_target(const DynamicsSettings& s, std::uint32_t c, double x) noexcept {
    double atten;
    if (s.expand) {
        atten = x - dsp::expander_curve_db(x, s.gate_threshold, kExpandRatio, kExpandKneeDb);
    } else {
        if (!open_[c] && x >= s.gate_threshold) {
            open_[c] = true;
            hold_left_[c] = s.hold_samples;
        } else if (open_[c]) {
            if (x >= s.gate_threshold - s.hysteresis_db) hold_left_[c] = s.hold_samples;
            else if (hold_left_[c] > 0.0) hold_left_[c] -= 1.0;
            else open_[c] = false;
        }
        atten = open_[c] ? 0.0 : s.range_db;
    }
    return atten > s.range_db ? s.range_db : atten;
}

void DynamicsSection::process(const DynamicsSettings& s, const double* key, std::uint32_t channels,
                              double* gain) noexcept {
    // Peak for the compressor and the expander (their times then measure as
    // set), the envelope for the gate's open and close decision.
    double peak[kMaxCh], held[kMaxCh];
    double peak_max = -400.0, held_max = -400.0;
    for (std::uint32_t c = 0; c < channels; ++c) {
        peak[c] = dsp::gain_to_db(std::fabs(key[c]), -400.0);
        held[c] = dsp::gain_to_db(env_[c].process(key[c]), -400.0);
        if (peak[c] > peak_max) peak_max = peak[c];
        if (held[c] > held_max) held_max = held[c];
    }
    const double knee = s.soft_w * kSoftKneeDb;
    const double ratio = s.ratio >= kLimiterRatio ? 1e9 : s.ratio;
    for (std::uint32_t c = 0; c < channels; ++c) {
        const double x = s.link * peak_max + (1.0 - s.link) * peak[c];
        const double red = comp_[c].process(x - dsp::compressor_curve_db(x, s.comp_threshold, ratio, knee));
        const double g_level = s.expand ? x : s.link * held_max + (1.0 - s.link) * held[c];
        const double atten = gate_[c].process(gate_target(s, c, g_level));
        const double comp = dsp::db_to_gain(s.makeup_db - red);
        // The mix blends the compressor alone; the gate follows it.
        gain[c] = (1.0 + s.comp_w * s.mix * (comp - 1.0)) * dsp::db_to_gain(-atten * s.gate_w);
        if (c == 0) {
            comp_db_ = red * s.comp_w;
            gate_db_ = atten * s.gate_w;
        }
    }
}

}  // namespace sonora::native::channel
