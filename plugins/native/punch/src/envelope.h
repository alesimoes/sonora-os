// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gain-reduction envelope of one channel, in dB: the branching peak
// detector of Giannoulis et al. (dynamics.h), and on top of it the two
// positions that do not follow it alone (ADR-0409).
//
// "10:1 opto": an optical cell recovers in two parts, a quick one and a slow
// one whose depth and length grow with how long it was lit (the behaviour of
// photoresistive levellers, common/dsp opto.h). Here a second follower
// charges from the first in kChargeSeconds and discharges kTail times slower
// than the release knob (20 s at its 3.5 s end); the reduction is the larger
// of the first and kMemory of the second. A short hit hardly charges it, so
// it releases as set; a held note leaves the tail.
#pragma once

#include "sonora/dsp/dynamics.h"

namespace sonora::native::punch {

constexpr double kChargeSeconds = 0.3;
constexpr double kTail = 20.0 / 3.5;
constexpr double kMemory = 0.6;
constexpr double kAllLagSeconds = 0.0003;
constexpr double kAllReleaseScale = 0.6;

class Envelope {
public:
    void set_times(double attack_s, double release_s, bool opto, bool all, double sample_rate) noexcept {
        if (all) {
            attack_s += kAllLagSeconds;
            release_s *= kAllReleaseScale;
        }
        fast_.set_times(attack_s, release_s, sample_rate);
        slow_.set_times(kChargeSeconds, release_s * kTail, sample_rate);
        // Leaving the position drops the tail: it belongs to that cell only.
        if (!opto) slow_.reset(0.0);
        opto_ = opto;
    }
    void reset() noexcept {
        fast_.reset(0.0);
        slow_.reset(0.0);
    }
    double process(double reduction_db) noexcept SONORA_RT {
        const double f = fast_.process(reduction_db);
        if (!opto_) return f;
        const double s = kMemory * slow_.process(f);
        return f > s ? f : s;
    }

private:
    dsp::BranchingSmoother fast_, slow_;
    bool opto_ = false;
};

}  // namespace sonora::native::punch
