// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pieces the AS-2A's tube stages are solved from, per sample (ADR-0356).
//
// Method: modified nodal analysis with trapezoidal companion models for the
// capacitors (L. O. Chua and P.-M. Lin, Computer-Aided Analysis of
// Electronic Circuits, 1975; the rule SPICE itself defaults to), reduced to
// the nonlinear ports as in the DK method (D. T. Yeh, J. S. Abel and J. O.
// Smith, "Automated physical modeling of nonlinear audio circuits for
// real-time audio effects, part I", IEEE TASLP 18(4), 2010). Every stage
// reduces to the same shape: the tube's two port voltages are affine in its
// two currents,
//
//     vgk = cg - kgg ig - kgp ip        vpk = cp - kpp ip - kpg ig
//
// where cg and cp carry the capacitors' history and the signal, and the k's
// the resistances the currents flow through. The tube's law closes the
// system, and Newton's method solves it (Koren's law is C1, and the
// iteration starts from last sample's solution).
//
// Nothing here allocates, locks or throws.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/as2a_tables.h"
#include "sonora/rt.h"

namespace sonora::dsp::as2a {

// A resistor in parallel with a capacitor (a cathode bypass). The capacitor
// current is i_c = gc v + j, j being the trapezoid's history.
struct Cathode {
    double r = 1.0, gc = 0.0, g = 1.0;  // g = 1 / r + gc, the stage's cathode conductance
    double j = 0.0;
    void prepare(double r_ohms, double c_farads, double dt) noexcept {
        r = r_ohms;
        gc = 2.0 * c_farads / dt;
        g = 1.0 / r + gc;
        j = 0.0;
    }
    // The state at DC: the capacitor charged to vk, no current through it.
    void settle(double vk) noexcept { j = -gc * vk; }
    void update(double vk) noexcept {
        const double ic = gc * vk + j;
        j = -gc * vk - ic;
    }
};

// A coupling capacitor into a grid leak, seen from the stage before it
// (a source `vs` behind its own output resistance `rth`) and from the grid
// it feeds:
//
//     vs --- Rth --- C --- g --- Rleak --- gnd         (g also draws ig)
//
// The previous stage solved with the load (a, b) = the capacitor and leak
// alone, so its own output resistance is already in `vs`. When the grid
// draws current the source sags by Rth times the extra current, which is
// the one place Rth enters: grid() and update() take it from there.
struct Coupler {
    double gc = 0.0, r = 1e6, rth = 0.0;
    double d0 = 1.0;     // 1 + gc r
    double d = 1.0;      // 1 + gc (r + rth)
    double a = 0.0;      // load current = a vs + b, b = j / d0
    double alpha = 0.0;  // grid = alpha vs + r j / d0 - beta ig
    double beta = 0.0;
    double j = 0.0;      // the capacitor's history: i = gc vc + j
    void prepare(double c_farads, double r_leak, double r_source, double dt) noexcept {
        gc = 2.0 * c_farads / dt;
        r = r_leak;
        rth = r_source;
        d0 = 1.0 + gc * r;
        d = 1.0 + gc * (r + rth);
        a = gc / d0;
        alpha = r * gc / d0;
        beta = r * (1.0 + gc * rth) / d;
        j = 0.0;
    }
    double load_b() const noexcept { return j / d0; }
    double grid(double vs) const noexcept { return alpha * vs + r * j / d0; }
    // DC: the capacitor carries the source's DC, the grid sits at 0 V.
    void settle(double vs_dc) noexcept { j = -gc * vs_dc; }
    void update(double vs, double ig) noexcept {
        const double i0 = (gc * vs + j) / d0;
        const double di = gc * r * ig / d;
        const double i = i0 + di;
        const double vg = r * (i - ig);
        const double vc = vs - rth * di - vg;
        j = -gc * vc - i;
    }
};

// Newton's method on the iteration's bounds: at most kMaxIter passes, steps
// limited so a wild first guess cannot throw the state out of the range the
// law is defined for, and the voltage tolerances below (a millionth of the
// smallest signal the calibration tone drives).
inline constexpr int kMaxIter = 12;
inline constexpr double kTolGridV = 1e-9;
inline constexpr double kTolPlateV = 1e-7;
inline constexpr double kMaxStepGridV = 5.0;
inline constexpr double kMaxStepPlateV = 100.0;

struct Port2 {
    double cg = 0.0, cp = 0.0;
    double kgg = 0.0, kgp = 0.0, kpg = 0.0, kpp = 0.0;
};

// One tube: unknowns (vgk, vpk) in/out, currents out. Returns the passes
// taken, or 0 when the iteration produced a non-finite value (the caller
// restores its operating point).
inline int newton2(const TubeEval& tube, const Port2& p, double& vgk, double& vpk, double& ip,
                   double& ig) noexcept SONORA_RT {
    TriodeCurrents c;
    for (int it = 1; it <= kMaxIter; ++it) {
        tube.eval(vgk, vpk, c);
        const double f1 = vgk - p.cg + p.kgg * c.ig + p.kgp * c.ip;
        const double f2 = vpk - p.cp + p.kpp * c.ip + p.kpg * c.ig;
        const double j11 = 1.0 + p.kgg * c.dig_dvgk + p.kgp * c.dip_dvgk;
        const double j12 = p.kgp * c.dip_dvpk;
        const double j21 = p.kpg * c.dig_dvgk + p.kpp * c.dip_dvgk;
        const double j22 = 1.0 + p.kpp * c.dip_dvpk;
        const double det = j11 * j22 - j12 * j21;
        if (!(std::fabs(det) > 1e-30)) return 0;
        double dg = (f1 * j22 - j12 * f2) / det;
        double dp = (j11 * f2 - j21 * f1) / det;
        if (!std::isfinite(dg) || !std::isfinite(dp)) return 0;
        double s = 1.0;
        if (std::fabs(dg) > kMaxStepGridV) s = kMaxStepGridV / std::fabs(dg);
        if (std::fabs(dp) * s > kMaxStepPlateV) s = kMaxStepPlateV / std::fabs(dp);
        dg *= s;
        dp *= s;
        vgk -= dg;
        vpk -= dp;
        if (std::fabs(dg) < kTolGridV && std::fabs(dp) < kTolPlateV) {
            // The last step was tiny: the currents move with it linearly.
            ip = c.ip - (c.dip_dvgk * dg + c.dip_dvpk * dp);
            ig = c.ig - c.dig_dvgk * dg;
            return it;
        }
    }
    tube.eval(vgk, vpk, c);
    ip = c.ip;
    ig = c.ig;
    return kMaxIter;
}

// Two tubes whose ports share resistors (the push-pull pair through the
// output transformer and the centre-tap resistor). y = (vgkA, vpkA, vgkB,
// vpkB), the currents i = (ipA, igA, ipB, igB), and
//     y = c - k i.
struct Port4 {
    double c[4] = {};
    double k[4][4] = {};
};

inline int newton4(const TubeEval& a, const TubeEval& b, const Port4& p, double y[4], double i[4]) noexcept SONORA_RT {
    TriodeCurrents ca, cb;
    for (int it = 1; it <= kMaxIter; ++it) {
        a.eval(y[0], y[1], ca);
        b.eval(y[2], y[3], cb);
        const double cur[4] = {ca.ip, ca.ig, cb.ip, cb.ig};
        // d(currents)/d(y): block diagonal, rows (ip, ig), columns (vgk, vpk).
        const double ji[4][4] = {
            {ca.dip_dvgk, ca.dip_dvpk, 0.0, 0.0},
            {ca.dig_dvgk, 0.0, 0.0, 0.0},
            {0.0, 0.0, cb.dip_dvgk, cb.dip_dvpk},
            {0.0, 0.0, cb.dig_dvgk, 0.0},
        };
        double m[4][5];
        for (int r = 0; r < 4; ++r) {
            double f = y[r] - p.c[r];
            for (int q = 0; q < 4; ++q) f += p.k[r][q] * cur[q];
            for (int q = 0; q < 4; ++q) {
                double s = (r == q) ? 1.0 : 0.0;
                for (int t = 0; t < 4; ++t) s += p.k[r][t] * ji[t][q];
                m[r][q] = s;
            }
            m[r][4] = f;
        }
        // Gaussian elimination with partial pivoting.
        for (int col = 0; col < 4; ++col) {
            int piv = col;
            for (int r = col + 1; r < 4; ++r)
                if (std::fabs(m[r][col]) > std::fabs(m[piv][col])) piv = r;
            if (!(std::fabs(m[piv][col]) > 1e-30)) return 0;
            if (piv != col)
                for (int q = col; q < 5; ++q) {
                    const double t = m[col][q];
                    m[col][q] = m[piv][q];
                    m[piv][q] = t;
                }
            for (int r = col + 1; r < 4; ++r) {
                const double f = m[r][col] / m[col][col];
                for (int q = col; q < 5; ++q) m[r][q] -= f * m[col][q];
            }
        }
        double dx[4];
        for (int r = 3; r >= 0; --r) {
            double s = m[r][4];
            for (int q = r + 1; q < 4; ++q) s -= m[r][q] * dx[q];
            dx[r] = s / m[r][r];
        }
        double s = 1.0;
        bool finite = true;
        for (int r = 0; r < 4; ++r) {
            finite = finite && std::isfinite(dx[r]);
            const double lim = (r & 1) ? kMaxStepPlateV : kMaxStepGridV;
            if (std::fabs(dx[r]) * s > lim) s = lim / std::fabs(dx[r]);
        }
        if (!finite) return 0;
        bool done = true;
        for (int r = 0; r < 4; ++r) {
            dx[r] *= s;
            y[r] -= dx[r];
            done = done && std::fabs(dx[r]) < ((r & 1) ? kTolPlateV : kTolGridV);
        }
        if (done) {
            i[0] = ca.ip - (ca.dip_dvgk * dx[0] + ca.dip_dvpk * dx[1]);
            i[1] = ca.ig - ca.dig_dvgk * dx[0];
            i[2] = cb.ip - (cb.dip_dvgk * dx[2] + cb.dip_dvpk * dx[3]);
            i[3] = cb.ig - cb.dig_dvgk * dx[2];
            return it;
        }
    }
    a.eval(y[0], y[1], ca);
    b.eval(y[2], y[3], cb);
    i[0] = ca.ip;
    i[1] = ca.ig;
    i[2] = cb.ip;
    i[3] = cb.ig;
    return kMaxIter;
}

}  // namespace sonora::dsp::as2a
