// SPDX-License-Identifier: GPL-3.0-or-later
//
// The push-pull stage's two parts that have a law of their own: a valve behind
// its screen resistor, and the output transformer's core. power_stage.cpp has
// the circuit around them and the sources.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/math.h"
#include "sonora/dsp/pentode.h"
#include "sonora/dsp/power_stage.h"

namespace sonora::dsp::power_stage {

// One half's grids and screens at one instant: everything that does not depend
// on the transformer. Currents are per valve.
struct Grid {
    double vx = 0.0;                 // the node before the stoppers
    double dvx = 0.0;                // d(vx) / d(plate of the inverter)
    double vg1k = 0.0, dvg1k = 1.0;  // and d(vg1k) / d(vx)
    double scale = 0.0;              // Ip = scale * atan(Vpk / kvb)
    double ig = 0.0, ig2 = 0.0;
};

inline constexpr std::uint32_t kScreenIterations = 8;

// Vg2k behind the screen resistor, from the open voltage v0 = supply - Vk.
inline double screen_voltage(const PentodeDevice& d, double r, double vg1k, double v0) noexcept SONORA_RT {
    if (!(v0 > 0.0)) return 0.0;
    double x = v0;
    for (std::uint32_t i = 0; i < kScreenIterations && r > 0.0; ++i) {
        const double s = vg1k + x / d.mu;
        if (!(s > 0.0)) return v0;  // no screen current, no drop
        const double root = std::sqrt(s);
        const double f = x - v0 + r * s * root / d.kg2;
        const double step = f / (1.0 + 1.5 * r * root / (d.mu * d.kg2));
        x -= step;
        if (std::fabs(step) < 1e-6) break;
    }
    return x;
}

// Plate scale and screen current for a grid and an open screen voltage.
inline void valve(const PentodeDevice& d, double r_screen, double vg1k, double v0, double& scale,
                  double& ig2) noexcept SONORA_RT {
    const double vg2k = screen_voltage(d, r_screen, vg1k, v0);
    // At Vpk = kvb the knee's atan is pi / 4.
    const PentodeCurrents c = pentode_currents(d, vg1k, vg2k, d.kvb);
    scale = c.ip * (4.0 / kPi);
    ig2 = c.ig2;
}

inline double plate_current(double scale, double kvb, double vpk, double& slope) noexcept SONORA_RT {
    slope = 0.0;
    if (!(vpk > 0.0)) return 0.0;
    const double q = vpk / kvb;
    slope = scale / (kvb * (1.0 + q * q));
    return scale * std::atan(q);
}

// The Langevin function and its derivative; the series where coth - 1/x cancels.
inline void langevin(double x, double& l, double& dl) noexcept SONORA_RT {
    if (std::fabs(x) < 0.1) {
        const double x2 = x * x;
        l = x * (1.0 / 3.0 - x2 * (1.0 / 45.0 - x2 * (2.0 / 945.0 - x2 / 4725.0)));
        dl = 1.0 / 3.0 - x2 * (1.0 / 15.0 - x2 * (2.0 / 189.0 - x2 / 675.0));
        return;
    }
    const double coth = 1.0 / std::tanh(x);
    const double r = 1.0 / x;
    l = coth - r;
    dl = r * r + 1.0 - coth * coth;
}

struct CoreAt {
    double psi = 0.0, dpsi = 0.0, m = 0.0, m_irr = 0.0;
};

// The core at current i, from the last sample's i, m and m_irr.
inline CoreAt core_at(const CoreParams& p, double l_core, double i_last, double m_last, double irr_last,
                      double i) noexcept SONORA_RT {
    const double dh = i - i_last;
    double lan = 0.0, dlan = 0.0;
    langevin((i + p.alpha * m_last) / p.a, lan, dlan);
    const double man = p.m_sat * lan;
    const double dman = p.m_sat * dlan / p.a;
    const double d = man - irr_last;
    const double delta = dh > 0.0 ? 1.0 : (dh < 0.0 ? -1.0 : 0.0);
    double irr = irr_last, dirr = 0.0;
    if (delta * d > 0.0) {
        const double ad = std::fabs(d);
        double den = p.k - p.alpha * ad;
        if (den < 0.05 * p.k) den = 0.05 * p.k;
        const double f = ad / den;
        irr = irr_last + dh * f;
        dirr = f + std::fabs(dh) * dman * p.k / (den * den);
        // Mirr never passes the curve it chases.
        if (delta * (irr - man) > 0.0) {
            irr = man;
            dirr = dman;
        }
    }
    CoreAt e;
    e.m_irr = irr;
    e.m = irr + p.c * (man - irr);
    e.psi = l_core * (i + e.m);
    e.dpsi = l_core * (1.0 + (1.0 - p.c) * dirr + p.c * dman);
    return e;
}

}  // namespace sonora::dsp::power_stage
