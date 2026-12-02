// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A's output: the push-pull triodes V3A and V3B into transformer T2
// (ADR-0356, research section 1 and 4.4):
//
//   V2 plate --.047--(1M)--> V3A grid       V2 cathode --.047--(1M)--> V3B grid
//   V3A, V3B: cathode 330 || 330u each; plates to T2's primary, centre tap
//   to 220 V through the choke; T2 3200:600 turns into 600 ohm.
//
// The push-pull load. Let plate A sit x below the centre tap and plate B x
// above it (the primary's halves are tightly coupled), and let ipA and ipB
// be the plate currents. The 600 ohm reflects to 600 (3200/600)^2 = 17.07k
// across the whole primary; its ampere-turns need ipA - ipB = 4 x / 17.07k,
// so
//
//     x = (R_pp / 4) (ipA - ipB),      R_pp / 4 = 4.27k,
//
// the same "quarter" for each plate as a plate-to-ground load of R_pp / 2
// against the common-mode current. The centre-tap resistance (the choke,
// 100 ohm) carries both currents. These two relations are linear in the
// currents, so both tubes and their cathodes reduce to the four-port form
// newton4() solves (as2a_solve.h) - no one-sample lag between the tubes.
//
// The transformer's iron. The core's magnetising current is what OutputStage
// (transformer.h, with the Jiles-Atherton core) computes from the node
// voltage; it is a low-passed signal, so it is taken from the resistive
// solution above and subtracted through the tubes' own plate resistance
// (the Thevenin form OutputStage is built on): v = x - Rp i_m with Rp the
// plate resistance in parallel with R_pp / 4. The driver clip and the
// supply of OutputStage are set out of the way (a rail of 100 kV, no sag):
// the tubes are the driver here, and the centre tap's own sag is the slow
// resistance-capacitance below. The secondary is 2 / (3200/600) volts per
// volt of x.
#pragma once

#include <cstdint>

#include "sonora/dsp/as2a_solve.h"
#include "sonora/dsp/as2a_stage.h"
#include "sonora/dsp/transformer.h"
#include "sonora/rt.h"

namespace sonora::dsp::as2a {

class PushPull {
public:
    // Not real-time. `pre` supplies V2's operating point and output
    // resistances. Returns false when an operating point or the core does not
    // prepare.
    bool prepare(double dt, const TubeEval* tube, const Preamp& pre);
    void reset() noexcept SONORA_RT;
    // The couplers V2 drives: V2 reads their load, tick() advances them.
    const Coupler& plate_coupler() const noexcept { return ca_; }
    const Coupler& cathode_coupler() const noexcept { return cb_; }
    // One sample: V2's plate and cathode in, the secondary's volts out.
    double tick(double vp2, double vk2) noexcept SONORA_RT;

    double plate_current() const noexcept { return op_ip_; }      // each tube, amperes
    double plate_volts() const noexcept { return op_vp_; }        // each plate to ground, volts
    double plate_resistance() const noexcept { return rp_; }      // small signal, ohms
    double reflected_load_ohms() const noexcept { return r_half_ * 4.0; }
    // Plate currents of the last sample, for balance tests.
    double last_ip_a() const noexcept { return last_ip_a_; }
    double last_ip_b() const noexcept { return last_ip_b_; }
    double core_flux() const noexcept { return core_.flux(0); }
    std::uint64_t restarts() const noexcept { return restarts_; }
    std::uint64_t passes() const noexcept { return passes_; }
    std::uint64_t samples() const noexcept { return samples_; }

private:
    const TubeEval* tube_ = nullptr;
    Cathode ka_, kb_;
    Coupler ca_, cb_;
    OutputStage core_;
    double r_half_ = 1.0, rp_ = 1.0, gv_ = 1.0, inv_gv_ = 1.0, sag_k_ = 0.0;
    double y_[4] = {}, op_y_[4] = {};
    double op_ip_ = 0.0, op_vp_ = 0.0, op_ka_j_ = 0.0, op_ca_j_ = 0.0, op_cb_j_ = 0.0;
    double i_lp_ = 0.0;  // the centre tap's supply current, low-passed (the sag)
    double last_ip_a_ = 0.0, last_ip_b_ = 0.0;
    std::uint64_t restarts_ = 0, passes_ = 0, samples_ = 0;
};

}  // namespace sonora::dsp::as2a
