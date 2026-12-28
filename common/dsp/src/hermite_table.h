// SPDX-License-Identifier: GPL-3.0-or-later
//
// A smooth law of one variable as cubic Hermite pieces on a uniform grid,
// from its values and slopes (triode.h, Table). Built once, off the audio
// thread, then only read. Internal to common/dsp.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/rt.h"

namespace sonora::dsp {

struct HermiteTable {
    double lo = 0.0, hi = 0.0, inv_h = 0.0;
    int last = 0;
    std::vector<double> c;

    // law(x, y, dy) at every node; `per_unit` nodes to a unit of x.
    template <class F>
    void build(double from, double to, double per_unit, F law) {
        const auto n = static_cast<std::uint32_t>((to - from) * per_unit) + 1;
        const double h = 1.0 / per_unit;
        lo = from;
        inv_h = per_unit;
        hi = from + (n - 1) * h;
        last = static_cast<int>(n) - 2;
        c.assign(static_cast<std::size_t>(n - 1) * 4, 0.0);
        double f0 = 0.0, d0 = 0.0;
        law(from, f0, d0);
        for (std::uint32_t i = 0; i + 1 < n; ++i) {
            double f1 = 0.0, d1 = 0.0;
            law(from + (i + 1) * h, f1, d1);
            double* k = &c[static_cast<std::size_t>(i) * 4];
            k[0] = f0;
            k[1] = d0 * h;
            k[2] = 3.0 * (f1 - f0) - (2.0 * d0 + d1) * h;
            k[3] = 2.0 * (f0 - f1) + (d0 + d1) * h;
            f0 = f1;
            d0 = d1;
        }
    }
    // False outside the grid.
    bool eval(double x, double& y, double& dy) const noexcept SONORA_RT {
        if (!(x >= lo && x < hi)) return false;
        const double t = (x - lo) * inv_h;
        int i = static_cast<int>(t);
        i = i > last ? last : i;
        const double s = t - static_cast<double>(i);
        const double* k = &c[static_cast<std::size_t>(i) * 4];
        // Estrin's scheme: the lookup sits on the solve's chain of dependent
        // operations, and pairing the terms shortens it (triode_solve.h).
        const double s2 = s * s;
        y = (k[0] + k[1] * s) + (k[2] + k[3] * s) * s2;
        dy = ((k[1] + (2.0 * k[2]) * s) + (3.0 * k[3]) * s2) * inv_h;
        return true;
    }
};

}  // namespace sonora::dsp
