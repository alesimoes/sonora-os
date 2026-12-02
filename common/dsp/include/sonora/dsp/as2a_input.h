// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A's input: transformer T1, the 68k series pad, the 10k with its
// Limit switch, and the photocell as a shunt at the first grid (ADR-0356,
// research section 1):
//
//   in --T1 (0.5)--+--68k--A--[10k | Limit]--B--+-- grid of V1
//                  |                            |
//                 68k (across the secondary)   100k || cell
//
// - T1 is a turns ratio of 0.5 (4000:2000) with a magnetising high-pass and
//   a leakage low-pass, each a one-pole; the drawing gives turns, not iron,
//   so the corners are stand-ins (as2a_tubes.h). Linear in this version.
// - The 68k across the secondary loads an ideal source and changes nothing.
// - The rest is a divider solved exactly each sample, from the cell's
//   resistance in parallel with the 100k: node B is a Thevenin source
//   (vd behind rth) for the first grid, which draws grid current through
//   rth when it conducts.
// - Limit closed shorts the 10k (compress); open puts it in (limit). The
//   resistor moves toward its target in a couple of milliseconds, so a
//   switch never clicks.
// - The grid's input capacitance (Cgk plus Cgp times the stage gain, the
//   Miller effect) acts on vd with the Thevenin resistance: a one-pole
//   whose corner moves with the cell, as in the circuit. A matched one-pole
//   (a = 1 - exp(-dt / tau)), because the trapezoid's pole goes to -1 as
//   tau falls below dt and a short cell would ring at Nyquist.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::dsp::as2a {

class InputNetwork {
public:
    struct Drive {
        double vd = 0.0;      // B's open-circuit voltage after the grid capacitance, volts
        double rth = 0.0;     // its Thevenin resistance, ohms
        double node_a = 0.0;  // the junction of the 68k and the 10k / Limit, volts
    };
    // Not real-time. `dt` is the sample period of tick().
    void prepare(double dt);
    void reset() noexcept SONORA_RT;
    // The target of the Limit switch; the resistor follows it smoothly.
    void set_limit_closed(bool closed) noexcept { limit_target_ = closed ? 0.0 : 1.0; }
    // Snaps the smoothed switch to its target (reset, prepare).
    void snap_limit() noexcept SONORA_RT;
    // `v_primary` is the volts across T1's primary, `shunt_ohms` the cell.
    Drive tick(double v_primary, double shunt_ohms) noexcept SONORA_RT;
    // Node A alone, from the same arithmetic as tick() (so the same bits),
    // without the Miller pole: for a key that goes through the divider the
    // audio does.
    double node_a(double v_primary, double shunt_ohms) noexcept SONORA_RT;

private:
    struct Front {
        double vd_open, rth, node_a;
    };
    Front front(double v_primary, double shunt_ohms) noexcept SONORA_RT;
    double dt_ = 1.0;
    double a_hp_ = 0.0, a_lp_ = 1.0, a_limit_ = 0.0;
    double mag_lp_ = 0.0, lp_state_ = 0.0;
    double limit_target_ = 0.0, limit_pos_ = 0.0;  // 0 = closed (10k shorted), 1 = open (10k in)
    double miller_y_ = 0.0;
    double miller_tau_key_ = -1.0, miller_a_ = 1.0;
};

}  // namespace sonora::dsp::as2a
