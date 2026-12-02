// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A's two voltage-amplifier stages: V1, a 12AX7 with the photocell
// at its grid, and V2, the concertina phase splitter (ADR-0356, research
// section 1):
//
//   grid(B)--V1: 220k plate to 180 V, cathode 1k || 330u --.033--+-- V2 grid
//                                                              1M leak
//   V2: 22k plate load (to 180 V), 22k cathode load (to ground), 12AX7
//   plate --.047--(1M)--> V3A grid       cathode --.047--(1M)--> V3B grid
//
// Both are solved per sample from the circuit (as2a_solve.h): the tube's
// Koren law with its grid current, the cathode bypass, and the capacitors'
// charge, so a loud passage blocks the coupling capacitors as the circuit
// does. V1 and V2 share the .033 coupling capacitor, which V2 owns the
// state of; V2 loads its plate and cathode with the .047 couplers that
// the push-pull stage (as2a_output.h) owns.
#pragma once

#include <cstdint>

#include "sonora/dsp/as2a_solve.h"
#include "sonora/dsp/as2a_tables.h"
#include "sonora/rt.h"

namespace sonora::dsp::as2a {

class Preamp {
public:
    struct Out {
        double vp2 = 0.0;  // V2's plate, volts to ground
        double vk2 = 0.0;  // V2's cathode, volts to ground
    };
    // Not real-time. `tube` points at the 12AX7 evaluator (lives as long
    // as this object). Returns false when an operating point does not
    // solve.
    bool prepare(double dt, const TubeEval* tube);
    void reset() noexcept SONORA_RT;
    // `vd` and `rth`: node B's Thevenin source (as2a_input.h). `ca` and
    // `cb` are the couplers V2's plate and cathode drive (their history is
    // read here and advanced by the output stage).
    Out tick(double vd, double rth, const Coupler& ca, const Coupler& cb) noexcept SONORA_RT;

    // The operating point, from prepare(). Currents in amperes.
    double v1_plate_current() const noexcept { return op_ip1_; }
    double v2_plate_current() const noexcept { return op_ip2_; }
    double v2_plate_volts() const noexcept { return op_vp2_; }
    double v2_cathode_volts() const noexcept { return op_vk2_; }
    // V2's output resistances at the operating point, for the output stage's
    // grid-current drop (small signal, ohms).
    double plate_output_ohms() const noexcept { return rout_p_; }
    double cathode_output_ohms() const noexcept { return rout_k_; }
    std::uint64_t restarts() const noexcept { return restarts_; }
    std::uint64_t passes() const noexcept { return passes_; }
    std::uint64_t samples() const noexcept { return samples_; }

private:
    const TubeEval* tube_ = nullptr;
    Cathode k1_;
    Coupler c1_;  // the .033 between V1's plate and V2's grid
    double y1_[2] = {}, y2_[2] = {};  // (vgk, vpk) of V1 and V2: Newton's start
    double op_y1_[2] = {}, op_y2_[2] = {};
    double op_ip1_ = 0.0, op_ip2_ = 0.0, op_vp2_ = 0.0, op_vk2_ = 0.0;
    double op_k1_j_ = 0.0, op_c1_j_ = 0.0;
    double rout_p_ = 0.0, rout_k_ = 0.0;
    std::uint64_t restarts_ = 0, passes_ = 0, samples_ = 0;
};

}  // namespace sonora::dsp::as2a
