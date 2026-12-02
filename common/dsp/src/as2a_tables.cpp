// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/as2a_tables.h"

#include <cmath>

namespace sonora::dsp::as2a {

bool TubeTable::build(const TriodeDevice& dev, double grid_lo, double grid_hi, double grid_step, double plate_hi,
                      double plate_step) {
    if (!(grid_hi > grid_lo) || !(grid_step > 0.0) || !(plate_hi > 0.0) || !(plate_step > 0.0)) return false;
    ng_ = static_cast<std::uint32_t>(std::lround((grid_hi - grid_lo) / grid_step));
    np_ = static_cast<std::uint32_t>(std::lround(plate_hi / plate_step));
    if (ng_ < 2 || np_ < 2) return false;
    hg_ = (grid_hi - grid_lo) / ng_;
    hp_ = plate_hi / np_;
    inv_hg_ = 1.0 / hg_;
    inv_hp_ = 1.0 / hp_;
    grid_lo_ = grid_lo;
    grid_hi_ = grid_hi;
    plate_hi_ = plate_hi;
    nodes_.assign(static_cast<std::size_t>(ng_ + 1) * (np_ + 1), Node{});
    // The mixed derivative: a central difference of the analytic gm along
    // the plate axis (one-sided at vpk = 0), a hundredth of a cell wide.
    const double dl = hp_ * 0.01;
    for (std::uint32_t i = 0; i <= ng_; ++i) {
        const double x = grid_lo_ + hg_ * i;
        for (std::uint32_t j = 0; j <= np_; ++j) {
            const double y = hp_ * j;
            const TriodeCurrents c = triode_currents(TriodeLaw::Koren, dev, x, y);
            const TriodeCurrents hi = triode_currents(TriodeLaw::Koren, dev, x, y + dl);
            double fxy;
            if (j == 0) {
                fxy = (hi.dip_dvgk - c.dip_dvgk) / dl;
            } else {
                const TriodeCurrents lo = triode_currents(TriodeLaw::Koren, dev, x, y - dl);
                fxy = (hi.dip_dvgk - lo.dip_dvgk) / (2.0 * dl);
            }
            Node& n = nodes_[static_cast<std::size_t>(i) * (np_ + 1) + j];
            n.f = static_cast<float>(c.ip);
            n.fx = static_cast<float>(c.dip_dvgk);
            n.fy = static_cast<float>(c.dip_dvpk);
            n.fxy = static_cast<float>(fxy);
        }
    }
    return true;
}

namespace {

// The cubic Hermite basis at u in [0, 1] for an interval of width h: the
// weights of (f0, f1, h f0', h f1') in value[0..3], and of the derivative
// with respect to the real coordinate in deriv[0..3].
inline void hermite(double u, double h, double inv_h, double* value, double* deriv) noexcept SONORA_RT {
    const double u2 = u * u;
    const double u3 = u2 * u;
    value[0] = 2.0 * u3 - 3.0 * u2 + 1.0;
    value[1] = -2.0 * u3 + 3.0 * u2;
    value[2] = h * (u3 - 2.0 * u2 + u);
    value[3] = h * (u3 - u2);
    deriv[0] = (6.0 * u2 - 6.0 * u) * inv_h;
    deriv[1] = (-6.0 * u2 + 6.0 * u) * inv_h;
    deriv[2] = 3.0 * u2 - 4.0 * u + 1.0;
    deriv[3] = 3.0 * u2 - 2.0 * u;
}

}  // namespace

void TubeTable::eval(double vgk, double vpk, double& ip, double& dip_dvgk, double& dip_dvpk) const noexcept SONORA_RT {
    const double fx = (vgk - grid_lo_) * inv_hg_;
    const double fy = vpk * inv_hp_;
    std::uint32_t ix = static_cast<std::uint32_t>(fx);
    std::uint32_t iy = static_cast<std::uint32_t>(fy);
    if (ix >= ng_) ix = ng_ - 1;
    if (iy >= np_) iy = np_ - 1;
    const double u = fx - ix;
    const double v = fy - iy;
    double bx[4], dbx[4], by[4], dby[4];
    hermite(u, hg_, inv_hg_, bx, dbx);
    hermite(v, hp_, inv_hp_, by, dby);
    const Node* base = &nodes_[static_cast<std::size_t>(ix) * (np_ + 1) + iy];
    const Node& n00 = base[0];
    const Node& n01 = base[1];
    const Node& n10 = base[np_ + 1];
    const Node& n11 = base[np_ + 2];
    // Rows: f at x0, f at x1, fx at x0, fx at x1; columns the same along y.
    const double d[4][4] = {
        {n00.f, n01.f, n00.fy, n01.fy},
        {n10.f, n11.f, n10.fy, n11.fy},
        {n00.fx, n01.fx, n00.fxy, n01.fxy},
        {n10.fx, n11.fx, n10.fxy, n11.fxy},
    };
    double r[4], rd[4];
    for (int p = 0; p < 4; ++p) {
        r[p] = d[p][0] * by[0] + d[p][1] * by[1] + d[p][2] * by[2] + d[p][3] * by[3];
        rd[p] = d[p][0] * dby[0] + d[p][1] * dby[1] + d[p][2] * dby[2] + d[p][3] * dby[3];
    }
    ip = bx[0] * r[0] + bx[1] * r[1] + bx[2] * r[2] + bx[3] * r[3];
    dip_dvgk = dbx[0] * r[0] + dbx[1] * r[1] + dbx[2] * r[2] + dbx[3] * r[3];
    dip_dvpk = bx[0] * rd[0] + bx[1] * rd[1] + bx[2] * rd[2] + bx[3] * rd[3];
    // Hermite overshoot can dip below zero in the knee; the law never does.
    if (ip < 0.0) {
        ip = 0.0;
        dip_dvgk = 0.0;
        dip_dvpk = 0.0;
    }
}

double dc_plate_current(const TriodeDevice& dev, double vb, double rp_ohms, double rk_ohms, double vgate) {
    double lo = 0.0;
    double hi = vb / (rp_ohms + rk_ohms);
    for (int i = 0; i < 100; ++i) {
        const double m = 0.5 * (lo + hi);
        const TriodeCurrents c =
            triode_currents(TriodeLaw::Koren, dev, vgate - rk_ohms * m, vb - (rp_ohms + rk_ohms) * m);
        if (m - c.ip > 0.0) hi = m; else lo = m;
    }
    return 0.5 * (lo + hi);
}

}  // namespace sonora::dsp::as2a
