// SPDX-License-Identifier: GPL-3.0-or-later
//
// See as2a_sidechain_tubes.h. Koren's triode comes from triode.h (the one
// implementation); the pentode is Koren's published pentode form:
//   E1  = (Vg2k / kp) ln(1 + exp(kp (1/mu + Vg1k / Vg2k)))
//   Ip  = 2 E1^ex / kg1 x atan(Vpk / kvb)           (E1 > 0)
//   Ig2 = (Vg2k / mu + Vg1k)^ex / kg2               (> 0)
#include "as2a_sidechain_tubes.h"

#include <cmath>
#include <cstddef>

#include "sonora/dsp/math.h"
#include "sonora/dsp/triode.h"

namespace sonora::dsp::as2a_sc {

namespace {

double softplus(double x) noexcept SONORA_RT {
    return x > 0.0 ? x + std::log1p(std::exp(-x)) : std::log1p(std::exp(x));
}

// One tube's cathode-side numbers at a given grid-cathode voltage, for the
// pair or half of it; plate current by bisection on the plate's own drop.
struct Sample {
    double vin = 0.0, ip = 0.0;
};

double bisect_current(double hi, double (*f)(double, const void*), const void* ctx) {
    double lo = 0.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (f(mid, ctx) > mid) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

struct JoinedCtx {
    const TriodeDevice* dev;
    double vgk, ig;
};

// The pair's plate current at a trial plate current ip: both sections
// carry the same current, so the map is twice one section's.
double joined_map(double ip, const void* p) {
    const auto& c = *static_cast<const JoinedCtx*>(p);
    const double vpk = kTriodeSupplyV - ip * (kTriodePlateOhms + kTriodeDecoupleOhms) -
                       (ip + c.ig) * kTriodeCathodeOhms;
    return 2.0 * triode_currents(TriodeLaw::Koren, *c.dev, c.vgk, vpk).ip;
}

std::vector<Sample> sweep_joined(const TriodeDevice& dev) {
    constexpr int kPoints = 4001;
    std::vector<Sample> s(kPoints);
    for (int k = 0; k < kPoints; ++k) {
        const double vgk = -6.0 + 10.0 * k / (kPoints - 1);
        // Both grids conduct: twice one section's grid current.
        const double ig = 2.0 * triode_currents(TriodeLaw::Koren, dev, vgk, 100.0).ig;
        const double hi = std::fmax((kTriodeSupplyV - ig * kTriodeCathodeOhms) /
                                        (kTriodePlateOhms + kTriodeDecoupleOhms + kTriodeCathodeOhms), 0.0);
        const JoinedCtx ctx{&dev, vgk, ig};
        const double ip = bisect_current(hi, joined_map, &ctx);
        s[k].ip = ip;
        s[k].vin = vgk + (ip + ig) * kTriodeCathodeOhms + ig * (kStopperOhms + kGridJoinOhms);
    }
    return s;
}

// Long-tailed reading: section 2's grid at ground, its plate on the supply;
// section 1 carries the input and the 220k. Swept in the shared cathode
// voltage vk, which fixes section 2 and so the current section 1 must carry.
struct LtpCtx {
    const TriodeDevice* dev;
    double vk, vgk1;
};

double ltp_plate_map(double ip, const void* p) {
    const auto& c = *static_cast<const LtpCtx*>(p);
    const double vpk = kTriodeSupplyV - ip * (kTriodePlateOhms + kTriodeDecoupleOhms) - c.vk;
    return triode_currents(TriodeLaw::Koren, *c.dev, c.vgk1, vpk).ip;
}

double ltp_ip1(const TriodeDevice& dev, double vk, double vgk1) {
    const LtpCtx ctx{&dev, vk, vgk1};
    const double hi = std::fmax((kTriodeSupplyV - vk) / (kTriodePlateOhms + kTriodeDecoupleOhms), 0.0);
    return bisect_current(hi, ltp_plate_map, &ctx);
}

double ltp_cathode_current_1(const TriodeDevice& dev, double vk, double vgk1) {
    const double ip = ltp_ip1(dev, vk, vgk1);
    return ip + triode_currents(TriodeLaw::Koren, dev, vgk1, 100.0).ig;
}

// The current section 2 draws at cathode voltage vk.
double ltp_ip2(const TriodeDevice& dev, double vk) {
    return triode_currents(TriodeLaw::Koren, dev, -vk, kTriodeSupplyV - vk).ip;
}

std::vector<Sample> sweep_long_tailed(const TriodeDevice& dev) {
    // Section 1 cuts off where the tail current is section 2's alone.
    double lo = 0.0, hi = 20.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (mid / kTriodeCathodeOhms > ltp_ip2(dev, mid)) hi = mid; else lo = mid;
    }
    const double vk_min = hi;
    constexpr int kPoints = 1200;
    std::vector<Sample> s(kPoints);
    for (int k = 0; k < kPoints; ++k) {
        const double vk = vk_min + 0.02 + 8.0 * k / (kPoints - 1);
        const double want = vk / kTriodeCathodeOhms - ltp_ip2(dev, vk);
        double glo = -40.0, ghi = 6.0;
        for (int i = 0; i < 50; ++i) {
            const double mid = 0.5 * (glo + ghi);
            if (ltp_cathode_current_1(dev, vk, mid) < want) glo = mid; else ghi = mid;
        }
        const double vgk1 = 0.5 * (glo + ghi);
        s[k].ip = ltp_ip1(dev, vk, vgk1);
        const double ig = triode_currents(TriodeLaw::Koren, dev, vgk1, 100.0).ig;
        s[k].vin = vgk1 + vk + ig * (kStopperOhms + kGridJoinOhms);
        if (k > 0 && s[k].vin < s[k - 1].vin) s[k].vin = s[k - 1].vin;
    }
    return s;
}

// Linear interpolation of the swept curve at x (clamped to its ends).
double curve_at(const std::vector<Sample>& s, double x, double Sample::*field, std::size_t& hint) {
    if (x <= s.front().vin) return s.front().*field;
    if (x >= s.back().vin) return s.back().*field;
    while (hint + 1 < s.size() && s[hint + 1].vin < x) ++hint;
    while (hint > 0 && s[hint].vin > x) --hint;
    const Sample& a = s[hint];
    const Sample& b = s[hint + 1];
    const double d = b.vin - a.vin;
    const double t = d > 0.0 ? (x - a.vin) / d : 0.0;
    return a.*field + t * (b.*field - a.*field);
}

}  // namespace

double pentode_core(double vgk, double vg2, const PentodeSet& p) noexcept {
    const double e1 = vg2 / p.kp * softplus(p.kp * (1.0 / p.mu + vgk / vg2));
    return 2.0 * std::pow(e1, p.ex) / p.kg1;
}

double pentode_screen_current(double vgk, double vg2, const PentodeSet& p) noexcept {
    const double e = vg2 / p.mu + vgk;
    return e > 0.0 ? std::pow(e, p.ex) / p.kg2 : 0.0;
}

double pentode_screen_node(double vgk, double vc, double v_guess) noexcept {
    const PentodeSet& p = kPentode;
    double v = clamp(v_guess, 5.0, 300.0);
    for (int i = 0; i < 2; ++i) {
        const double e = v / p.mu + vgk;
        const double ig2 = e > 0.0 ? std::pow(e, p.ex) / p.kg2 : 0.0;
        const double dig2 = e > 0.0 ? p.ex * std::pow(e, p.ex - 1.0) / (p.mu * p.kg2) : 0.0;
        const double g = (kPentodeSupplyV - v) / kScreenFeedOhms - ig2 - (v - vc) / kScreenSeriesOhms;
        const double d = -1.0 / kScreenFeedOhms - dig2 - 1.0 / kScreenSeriesOhms;
        v = clamp(v - g / d, 5.0, 300.0);
    }
    return v;
}

double pentode_plate(double core, double vp_guess) noexcept {
    const PentodeSet& p = kPentode;
    double vp = clamp(vp_guess, 0.0, kPentodeSupplyV);
    for (int i = 0; i < 6; ++i) {
        const double u = vp / p.kvb;
        const double f = vp + kPentodePlateOhms * core * std::atan(u) - kPentodeSupplyV;
        const double d = 1.0 + kPentodePlateOhms * core / p.kvb / (1.0 + u * u);
        vp = clamp(vp - f / d, 0.0, kPentodeSupplyV);
    }
    return vp;
}

namespace {

struct PentodeRow {
    double ik, vg2, vp;
};

PentodeRow pentode_row(double vk) {
    // DC: no current in the bypass branch, so Vg2 = supply - 220k x Ig2;
    // the residual rises with Vg2, so bisection is safe (a damped fixed
    // point diverges against 220k).
    double a = 0.0, b = kPentodeSupplyV;
    for (int i = 0; i < 80; ++i) {
        const double m = 0.5 * (a + b);
        if (m - (kPentodeSupplyV - kScreenFeedOhms * pentode_screen_current(-vk, m)) > 0.0) b = m;
        else a = m;
    }
    const double vg2 = 0.5 * (a + b);
    const double core = pentode_core(-vk, vg2);
    double lo = 0.0, hi = kPentodeSupplyV;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (mid + kPentodePlateOhms * core * std::atan(mid / kPentode.kvb) > kPentodeSupplyV) hi = mid;
        else lo = mid;
    }
    const double ik = core * std::atan(lo / kPentode.kvb) + pentode_screen_current(-vk, vg2);
    return {ik, vg2, lo};
}

}  // namespace

PentodeOp pentode_operating_point() {
    double lo = 0.0, hi = 40.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (pentode_row(mid).ik * kPentodeCathodeOhms > mid) lo = mid; else hi = mid;
    }
    const PentodeRow r = pentode_row(lo);
    return {lo, r.vg2, r.vp};
}

std::vector<double> build_triode_table(As2aPairWiring wiring) {
    const TriodeDevice dev;  // 12AX7, Koren's published set (triode.h)
    const std::vector<Sample> sw =
        wiring == As2aPairWiring::Joined ? sweep_joined(dev) : sweep_long_tailed(dev);
    std::size_t hint = 0;
    const double ip0 = curve_at(sw, 0.0, &Sample::ip, hint);
    std::vector<double> t(kTableSize);
    const double step = 2.0 * kTableSpanV / (kTableSize - 1);
    hint = 0;
    for (int j = 0; j < kTableSize; ++j) {
        const double ip = curve_at(sw, -kTableSpanV + j * step, &Sample::ip, hint);
        t[j] = -(ip - ip0) * kTriodePlateOhms;
    }
    return t;
}

}  // namespace sonora::dsp::as2a_sc
