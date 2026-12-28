// SPDX-License-Identifier: GPL-3.0-or-later
//
// The push-pull stage's two parts that have a law of their own: a valve behind
// its screen resistor, and the output transformer's core. power_stage.cpp has
// the circuit around them and the sources. Their transcendental functions are
// tables: a sample asks for a dozen of them.
#pragma once

#include <cmath>
#include <cstdint>

#include "hermite_table.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/pentode.h"
#include "sonora/dsp/power_stage.h"

namespace sonora::dsp::power_stage {

// One half's valve for a grid and an open screen voltage. Per valve.
struct ValveAt {
    double scale = 0.0, dscale = 0.0;  // Ip = scale * atan(Vpk / kvb), and d(scale) / d(vg1k)
    double ig2 = 0.0, dig2 = 0.0;
};

// Koren's law (pentode.h) behind a screen resistor. With z = kp (1/mu + Vg1k /
// Vg2k), its E1 is Vg2k / kp * softplus(z), so E1^ex is a function of Vg2k
// times one of z: two tables.
class ValveLaw {
public:
    // Not real-time.
    void build(const PentodeDevice& d, double r_screen) {
        d_ = d;
        a_ = r_screen / d.kg2;
        gain_ = 2.0 / d.kg1;
        plate_.build(-kEdge, kEdge, 16.0, [&d](double z, double& y, double& dy) {
            const double s = std::log1p(std::exp(z));
            y = std::pow(s, d.ex);
            dy = d.ex * y / s / (1.0 + std::exp(-z));
        });
        screen_.build(kLowScreenV, 1600.0, 0.25, [&d](double x, double& y, double& dy) {
            y = std::pow(x / d.kp, d.ex);
            dy = d.ex * y / x;
        });
        atan_.build(-1.0, 1.0, 64.0, [](double t, double& y, double& dy) {
            y = std::atan(t);
            dy = 1.0 / (1.0 + t * t);
        });
    }

    // v0: the supply behind the screen resistor, over the cathode.
    ValveAt at(double vg1k, double v0) const noexcept SONORA_RT {
        ValveAt r;
        if (!(v0 > 0.0)) return r;
        // y = sqrt(Vg1k + Vg2k / mu) solves mu y^2 + (Rs / kg2) y^3 = mu Vg1k + v0:
        // convex, so Newton descends onto it from the root without the resistor.
        double x = v0, dx = 0.0;
        const double c = d_.mu * vg1k + v0;
        if (c > 0.0) {
            double y = std::sqrt(c / d_.mu);
            for (std::uint32_t i = 0; i < kScreenIterations && a_ > 0.0; ++i) {
                const double step = (y * y * (d_.mu + a_ * y) - c) / (y * (2.0 * d_.mu + 3.0 * a_ * y));
                y -= step;
                if (step < 1e-5 * y) break;
            }
            const double dy = d_.mu / (y * (2.0 * d_.mu + 3.0 * a_ * y));
            const double y2 = y * y;
            r.ig2 = y2 * y / d_.kg2;
            r.dig2 = 3.0 * y2 * dy / d_.kg2;
            x = v0 - a_ * y2 * y;
            dx = -3.0 * a_ * y2 * dy;
        }
        if (!(x > 0.0)) return r;
        const double inv = 1.0 / x;
        const double z = d_.kp * (1.0 / d_.mu + vg1k * inv);
        if (z <= -kEdge) return r;  // under 1e-20 of the current at z = 0
        const double dz = d_.kp * inv * (1.0 - vg1k * inv * dx);
        double g, dg, w, dw;
        if (!plate_.eval(z, g, dg)) {
            g = std::pow(z, d_.ex);
            dg = d_.ex * g / z;
        }
        if (!screen_.eval(x, w, dw)) {
            w = std::pow(x / d_.kp, d_.ex);
            dw = d_.ex * w * inv;
        }
        r.scale = gain_ * w * g;
        r.dscale = gain_ * (dw * dx * g + w * dg * dz);
        return r;
    }

    // atan(Vpk / kvb), 0 under the cathode, and its slope. As a function of
    // (q - 1) / (q + 1) one short table serves every q.
    double knee(double vpk, double& slope) const noexcept SONORA_RT {
        slope = 0.0;
        if (!(vpk > 0.0)) return 0.0;
        const double r = d_.kvb / (vpk + d_.kvb);
        const double t = 1.0 - 2.0 * r;
        double y, dy;
        if (!atan_.eval(t, y, dy)) {
            y = 0.25 * kPi;
            dy = 0.5;
        }
        slope = 2.0 * r * r * dy / d_.kvb;
        return y + 0.25 * kPi;
    }

private:
    static constexpr double kEdge = 36.0;  // softplus(z) is z past it, to the last bit
    static constexpr double kLowScreenV = 8.0;
    static constexpr std::uint32_t kScreenIterations = 8;

    PentodeDevice d_;
    double a_ = 0.0, gain_ = 0.0;
    HermiteTable plate_, screen_, atan_;
};

struct CoreAt {
    double psi = 0.0, dpsi = 0.0, m = 0.0, m_irr = 0.0;
    double dm = 0.0, dirr = 0.0;  // by the current
};

// Jiles and Atherton's core (power_stage.cpp has the sources).
class CoreLaw {
public:
    // Not real-time.
    void build(const CoreParams& p, double l_core) {
        p_ = p;
        l_ = l_core;
        inv_a_ = 1.0 / p.a;
        langevin_.build(0.0, kEdge, 16.0, [](double x, double& l, double& dl) { langevin(x, l, dl); });
    }

    // At current i, from the last sample's i, m and m_irr.
    CoreAt at(double i_last, double m_last, double irr_last, double i) const noexcept SONORA_RT {
        const double dh = i - i_last;
        const double x = (i + p_.alpha * m_last) * inv_a_, size = std::fabs(x);
        double lan, dlan;
        if (!langevin_.eval(size, lan, dlan)) {
            const double r = 1.0 / size;  // coth is 1 there
            lan = 1.0 - r;
            dlan = r * r;
        }
        const double man = p_.m_sat * (x < 0.0 ? -lan : lan);
        const double dman = p_.m_sat * dlan * inv_a_;
        const double d = man - irr_last;
        CoreAt e;
        e.m_irr = irr_last;
        if (dh * d > 0.0) {
            const double ad = std::fabs(d);
            double den = p_.k - p_.alpha * ad;
            if (den < 0.05 * p_.k) den = 0.05 * p_.k;
            const double q = 1.0 / den;
            e.m_irr = irr_last + dh * ad * q;
            e.dirr = ad * q + std::fabs(dh) * dman * p_.k * q * q;
            // Mirr never passes the curve it chases.
            if (dh * (e.m_irr - man) > 0.0) {
                e.m_irr = man;
                e.dirr = dman;
            }
        }
        e.m = e.m_irr + p_.c * (man - e.m_irr);
        e.psi = l_ * (i + e.m);
        e.dm = (1.0 - p_.c) * e.dirr + p_.c * dman;
        e.dpsi = l_ * (1.0 + e.dm);
        return e;
    }

private:
    static constexpr double kEdge = 20.0;

    // coth(x) - 1/x and its derivative; the series where the two cancel.
    static void langevin(double x, double& l, double& dl) noexcept {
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

    CoreParams p_;
    double l_ = 1.0, inv_a_ = 1.0;
    HermiteTable langevin_;
};

}  // namespace sonora::dsp::power_stage
