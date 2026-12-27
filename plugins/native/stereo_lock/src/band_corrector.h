// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band's correction (ADR-0383 steps 2-5). Every control block it turns
// the band's tracked powers into three gains, the left and right balance
// gains and the side gain k, and between blocks it interpolates them per
// sample. Its output is a delta, corrected minus input, so a band whose
// gains are exactly one adds exactly zero.
#pragma once

#include <cstdint>

#include "band_tracker.h"
#include "sonora/rt.h"

namespace sonora::native::stereo_lock {

struct BandSettings {
    bool balance = false;    // correct the level imbalance
    double max_db = 3.0;     // the most either side moves, dB
    double target = 0.5;     // correlation below which the side narrows
    double amount = 0.0;     // 0..1, how far k may go below one
    double threshold = 0.5;  // dB of imbalance left alone
};

struct Ballistics {
    double attack = 1.0;   // one-pole coefficient per control block, correction growing
    double release = 1.0;  // and relaxing
};

// What kLawV2 adds to BandSettings (ADR-0388); `amount` is not read there.
struct V2Settings {
    double balance_depth = 0.5;  // 0..1, STRENGTH included
    double depth = 0.5;          // 0..1, STRENGTH included
    double range_db = 6.0;       // the most the side is turned down
};

// The soft dead band (ADR-0383 step 2): zero up to T, a smoothstep knee
// from T to 2T, and d itself above, so the curve and its slope have no kink
// and a large imbalance is corrected fully.
double soft_deadband(double d, double threshold) noexcept SONORA_RT;

struct Gains {
    double l = 1.0, r = 1.0, k = 1.0;
};

class BandCorrector {
public:
    void reset() noexcept;

    // Control rate: new targets from `in`, ballistics, and the gains the
    // next `frames` samples ramp to.
    void update(const BandTracker& in, const BandSettings& s, const Ballistics& b,
                std::uint32_t frames) noexcept SONORA_RT;

    // The same under kLawV2 (narrow_law.h). Both laws move the same two
    // smoothed corrections, so a change of law while playing glides.
    void update_v2(const BandTracker& in, const BandSettings& s, const V2Settings& v, const Ballistics& b,
                   std::uint32_t frames) noexcept SONORA_RT;

    // True while the band adds exactly nothing: the caller skips it.
    bool idle() const noexcept { return idle_; }

    // Sample `i` of the block; dl, dr: corrected minus input.
    void apply(std::uint32_t i, double l, double r, double& dl, double& dr) const noexcept SONORA_RT {
        const double t = static_cast<double>(i + 1) * inv_frames_;
        const double gl = from_.l + t * (to_.l - from_.l);
        const double gr = from_.r + t * (to_.r - from_.r);
        const double k = from_.k + t * (to_.k - from_.k);
        const double l1 = gl * l, r1 = gr * r;
        const double s1 = 0.5 * (l1 - r1) * (k - 1.0);
        dl = (l1 - l) + s1;
        dr = (r1 - r) - s1;
    }

    // What the band's correction is now (the editor's and the tests' view).
    double correction_db() const noexcept { return c_db_; }
    double side_gain() const noexcept { return to_.k; }
    const Gains& gains() const noexcept { return to_; }

private:
    double balance_target(const BandTracker& in, const BandSettings& s) const noexcept SONORA_RT;
    double side_target(const BandPowers& p, const Gains& g, const BandSettings& s) const noexcept SONORA_RT;
    Gains balance_gains(const BandPowers& p) const noexcept SONORA_RT;
    // The gains the next `frames` samples ramp to, the never-wider cap included.
    void ramp_to(const BandPowers& p, const Gains& g, std::uint32_t frames) noexcept SONORA_RT;

    double c_db_ = 0.0;     // smoothed balance correction: left +c, right -c, dB
    double k_corr_ = 1.0;   // smoothed side gain asked by the correlation stage
    double c_target_ = 0.0;
    double k_target_ = 1.0;
    // kLawV2's targets after the settled hold, dB.
    double c_held_ = 0.0;
    double k_held_db_ = 0.0;
    Gains from_, to_;
    double inv_frames_ = 1.0;
    bool idle_ = true;
};

}  // namespace sonora::native::stereo_lock
