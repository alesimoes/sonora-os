// SPDX-License-Identifier: GPL-3.0-or-later
//
// Koren's pentode law and the transformer-loaded stage (pentode.h).
#include "sonora/dsp/pentode.h"

#include <cmath>

namespace sonora::dsp {

namespace {

// log(1 + exp(z)) without overflow: for large z, exp(z) alone overflows
// long before the sum stops being z (kp = 150 makes z reach 1e4 at a
// grid of a few volts positive).
double softplus(double z) noexcept SONORA_RT {
    return z > 30.0 ? z + std::log1p(std::exp(-z)) : std::log1p(std::exp(z));
}

}  // namespace

PentodeCurrents pentode_currents(const PentodeDevice& d, double vg1k, double vg2k,
                                 double vpk) noexcept SONORA_RT {
    PentodeCurrents out;
    if (!(vg2k > 0.0)) return out;
    const double e1 = (vg2k / d.kp) * softplus(d.kp * (1.0 / d.mu + vg1k / vg2k));
    // (1 + sgn(E1)) is 2 above cutoff and 0 at or below it.
    if (e1 > 0.0) {
        const double scale = 2.0 * std::pow(e1, d.ex) / d.kg1;
        if (vpk > 0.0) {
            const double q = vpk / d.kvb;
            out.ip = scale * std::atan(q);
            out.dip_dvpk = scale / (d.kvb * (1.0 + q * q));
        }
    }
    const double s = vg1k + vg2k / d.mu;
    // Koren's screen law has its own fixed 3/2 power, not the plate's ex.
    if (s > 0.0) out.ig2 = std::pow(s, 1.5) / d.kg2;
    return out;
}

bool PentodeStage::prepare(const PentodeStageCircuit& circuit, const PentodeDevice& device) {
    c_ = circuit;
    d_ = device;
    max_iterations_ = 0;
    ip_rest_ = pentode_currents(d_, c_.grid_bias_v, c_.screen_v, c_.supply_v).ip;
    // The bracket's top: at vp = B+ + r_load Ip_rest the residual is
    // r_load Ip(vp) >= 0, and at vp = 0 it is -B+ - r_load Ip_rest < 0.
    vp_max_ = c_.supply_v + c_.r_load * ip_rest_;
    return ip_rest_ > 0.0 && std::isfinite(ip_rest_) && c_.r_load > 0.0;
}

double PentodeStage::residual(double vg1k, double vp, double& slope) const noexcept SONORA_RT {
    const PentodeCurrents i = pentode_currents(d_, vg1k, c_.screen_v, vp);
    slope = 1.0 + c_.r_load * i.dip_dvpk;
    return vp - c_.supply_v + c_.r_load * (i.ip - ip_rest_);
}

double PentodeStage::plate_voltage(double vin) const noexcept SONORA_RT {
    if (!(vin == vin)) vin = 0.0;  // NaN: the rest point, never a NaN plate
    if (vin > kMaxInputV) vin = kMaxInputV;
    if (vin < -kMaxInputV) vin = -kMaxInputV;
    const double vg1k = c_.grid_bias_v + vin;
    double lo = 0.0, hi = vp_max_;
    double vp = c_.supply_v;  // the rest point is the natural first guess
    if (vp > hi) vp = 0.5 * (lo + hi);
    std::uint32_t used = 0;
    for (std::uint32_t it = 0; it < kMaxIterations; ++it) {
        ++used;
        double slope = 1.0;
        const double r = residual(vg1k, vp, slope);
        if (r > 0.0) hi = vp; else lo = vp;
        if (std::fabs(r) < kToleranceV) break;
        double next = vp - r / slope;
        // A Newton step outside the bracket (the knee bends the residual
        // hard) falls back to bisection, which halves it every time. The
        // bracket is closed: past cutoff the residual is linear and Newton
        // lands exactly on the bracket's top, where it is the root (an open
        // bracket bisected there instead: 39 iterations, measured).
        if (!(next >= lo && next <= hi)) next = 0.5 * (lo + hi);
        vp = next;
    }
    if (used > max_iterations_) max_iterations_ = used;
    return vp;
}

double PentodeStage::tick(double vin) const noexcept SONORA_RT {
    return plate_voltage(vin) - c_.supply_v;
}

}  // namespace sonora::dsp
