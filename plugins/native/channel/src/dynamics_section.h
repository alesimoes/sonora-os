// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's compressor and gate/expander: one key per channel in, one gain
// per channel out. Feed-forward, log domain (Giannoulis et al. 2012); the
// gate's open and close thresholds and hold after Reiss and McPherson, ch. 6.
#pragma once

#include <cstdint>

#include "sonora/dsp/dynamics.h"
#include "sonora/rt.h"

namespace sonora::native::channel {

// Fixed voicing (ADR-0406 section 4).
constexpr double kSoftKneeDb = 10.0;
constexpr double kAttackSlowS = 0.030, kAttackFastS = 0.003;
constexpr double kGateAttackSlowS = 0.0015, kGateAttackFastS = 0.0001;
constexpr double kExpandRatio = 2.0, kExpandKneeDb = 6.0;
// The exponential release time is the time to recover 90 % (ADR-0406 section 4):
// tau = t / ln 10. A 63 % time constant took 2.3 times the knob to be heard as done.
constexpr double kReleaseTausTo90 = 2.302585092994046;  // ln 10
// The linear release law falls this far in one release time.
constexpr double kLinearReleaseDb = 20.0;
constexpr double kLimiterRatio = 99.9;  // from here up the ratio is infinite

struct DynamicsSettings {
    double comp_threshold, ratio, makeup_db, mix;  // mix 0..1
    double comp_w, soft_w;                         // section and knee crossfades
    double gate_threshold, range_db, hold_samples, hysteresis_db;
    double gate_w;
    bool expand;
    double link;  // 0..1
};

// Compressor attack and release on the gain reduction in dB: exponential, or a
// release at a constant number of dB per second.
class ReductionSmoother {
public:
    void set(double attack_s, double release_s, bool linear, double sample_rate) noexcept SONORA_RT;
    void reset() noexcept { y_ = 0.0; }
    double process(double target_db) noexcept SONORA_RT;

private:
    double attack_ = 0.0, release_ = 0.0, step_ = 0.0, y_ = 0.0;
    bool linear_ = false;
};

class DynamicsSection {
public:
    void prepare(double sample_rate) noexcept;
    void reset(double gate_range_db) noexcept SONORA_RT;
    void set_comp_times(bool fast, double release_s, bool linear) noexcept SONORA_RT;
    void set_gate_times(bool fast, double release_s) noexcept SONORA_RT;

    // key[c] for c < channels; gain[c] receives the linear gain.
    void process(const DynamicsSettings& s, const double* key, std::uint32_t channels, double* gain) noexcept SONORA_RT;

    // The reductions now applied to the first channel, dB, >= 0.
    double comp_reduction_db() const noexcept { return comp_db_; }
    double gate_reduction_db() const noexcept { return gate_db_; }

private:
    static constexpr std::uint32_t kMaxCh = 2;
    double gate_target(const DynamicsSettings& s, std::uint32_t c, double level_db) noexcept SONORA_RT;

    double rate_ = 48000.0;
    ReductionSmoother comp_[kMaxCh];
    dsp::BranchingSmoother gate_[kMaxCh];
    dsp::PeakFollower env_[kMaxCh];
    bool open_[kMaxCh] = {false, false};
    double hold_left_[kMaxCh] = {0.0, 0.0};
    double comp_db_ = 0.0, gate_db_ = 0.0;
};

}  // namespace sonora::native::channel
