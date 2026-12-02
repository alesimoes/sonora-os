// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Koren plate current of a triode as a table, for the AS-2A's eco mode
// (ADR-0356 decision 4: 1x, no oversampling, zero latency, class B CPU).
// The exp, log and pow of N. Koren's law ("Improved vacuum tube models for
// SPICE simulations", Glass Audio 8(5), 1996, eq. 4, as triode_currents()
// evaluates it) cost a hundred nanoseconds or more per call, and a sample
// needs several; a table lookup costs a tenth of that.
//
// The table is the same law sampled, not a waveshaper: bicubic Hermite
// interpolation (the cubic Hermite basis in each axis, as in F. N. Fritsch
// and R. E. Carlson, "Monotone piecewise cubic interpolation", SIAM J.
// Numer. Anal. 17(2), 1980, with the mixed derivative the tensor product
// needs taken by central differences of the analytic gm), from the current
// and its three derivatives at the nodes. C1 in both axes, so Newton sees
// a smooth function; measured against the law on random points above 0.2 mA
// with the grids the audio path uses (as2a_audio.cpp): worst relative error
// 5e-6 for the 12AX7 and 1e-4 for the output triode, in the current, and
// 5e-5 and 4e-4 in gm.
// Outside the table the law is called directly, so the table never limits
// what the circuit can do, only how fast the usual range runs.
//
// Built in prepare(); eval() allocates nothing.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/triode.h"
#include "sonora/rt.h"

namespace sonora::dsp::as2a {

class TubeTable {
public:
    // The sampled rectangle: vgk in [grid_lo, grid_hi] every grid_step,
    // vpk in [0, plate_hi] every plate_step volts. Not real-time.
    bool build(const TriodeDevice& dev, double grid_lo, double grid_hi, double grid_step, double plate_hi,
               double plate_step);
    bool built() const noexcept { return !nodes_.empty(); }
    bool contains(double vgk, double vpk) const noexcept {
        return vgk >= grid_lo_ && vgk < grid_hi_ && vpk >= 0.0 && vpk < plate_hi_;
    }
    // Plate current and its partials; the point must satisfy contains().
    void eval(double vgk, double vpk, double& ip, double& dip_dvgk, double& dip_dvpk) const noexcept SONORA_RT;

private:
    // f, df/dvgk, df/dvpk, d2f/dvgk dvpk at one node.
    struct Node {
        float f, fx, fy, fxy;
    };
    double grid_lo_ = 0.0, grid_hi_ = 0.0, plate_hi_ = 0.0;
    double inv_hg_ = 1.0, inv_hp_ = 1.0, hg_ = 1.0, hp_ = 1.0;
    std::uint32_t ng_ = 0, np_ = 0;  // intervals per axis
    std::vector<Node> nodes_;        // (ng_ + 1) x (np_ + 1), plate index fastest
};

// A device and, in eco, its table: what a stage evaluates.
struct TubeEval {
    TriodeDevice dev;
    const TubeTable* table = nullptr;  // null: evaluate the law directly

    // Plate and grid current and the three derivatives Newton needs, in
    // TriodeCurrents' convention (Koren: Ig = max(Vgk, 0) / RGI).
    void eval(double vgk, double vpk, TriodeCurrents& c) const noexcept SONORA_RT {
        if (vpk <= 0.0) {
            // Koren's E1 is negative here: no plate current. Grid current only.
            c = TriodeCurrents{};
            if (vgk > 0.0) {
                c.ig = vgk / dev.k_rgi;
                c.dig_dvgk = 1.0 / dev.k_rgi;
            }
            return;
        }
        if (table != nullptr && table->contains(vgk, vpk)) {
            c = TriodeCurrents{};
            table->eval(vgk, vpk, c.ip, c.dip_dvgk, c.dip_dvpk);
            if (vgk > 0.0) {
                c.ig = vgk / dev.k_rgi;
                c.dig_dvgk = 1.0 / dev.k_rgi;
            }
            return;
        }
        c = triode_currents(TriodeLaw::Koren, dev, vgk, vpk);
    }
};

// Solves the DC operating point of one stage by bisection (not real-time):
// the plate current at which vgate - rk i and vb - (rp + rk) i produce i.
// The map is monotone, so it cannot fail to converge.
double dc_plate_current(const TriodeDevice& dev, double vb, double rp_ohms, double rk_ohms, double vgate);

}  // namespace sonora::dsp::as2a
