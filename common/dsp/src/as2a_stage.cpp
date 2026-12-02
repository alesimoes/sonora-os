// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/as2a_stage.h"

#include "sonora/dsp/as2a_tubes.h"

namespace sonora::dsp::as2a {

bool Preamp::prepare(double dt, const TubeEval* tube) {
    tube_ = tube;
    const TriodeDevice& dev = tube->dev;
    // V1 at DC: the grid sits at 0 V (the leak), the cathode bypass and the
    // coupling capacitor are open, so only the 1k and the 220k are in.
    op_ip1_ = dc_plate_current(dev, kRail180, kV1PlateOhms, kV1CathodeOhms, 0.0);
    const double vk1 = op_ip1_ * kV1CathodeOhms;
    const double vp1 = kRail180 - op_ip1_ * kV1PlateOhms;
    // V2 at DC: 22k and 22k, the .047 couplers open.
    op_ip2_ = dc_plate_current(dev, kRail180, kV2PlateOhms, kV2CathodeOhms, 0.0);
    op_vk2_ = op_ip2_ * kV2CathodeOhms;
    op_vp2_ = kRail180 - op_ip2_ * kV2PlateOhms;
    if (!(op_ip1_ > 0.0) || !(op_ip2_ > 0.0)) return false;
    op_y1_[0] = -vk1;
    op_y1_[1] = vp1 - vk1;
    op_y2_[0] = -op_vk2_;
    op_y2_[1] = op_vp2_ - op_vk2_;

    // V2's small-signal figures give the output resistances the next stage's
    // grid current sags the source by: the plate sees its 22k in parallel
    // with the tube's own ra + (mu + 1) Rk; the cathode its 22k in parallel
    // with (ra + Rp) / (mu + 1).
    TriodeCurrents c2;
    tube->eval(op_y2_[0], op_y2_[1], c2);
    const double ra = 1.0 / c2.dip_dvpk;
    const double mu = c2.dip_dvgk / c2.dip_dvpk;
    const double r_into_plate = ra + (mu + 1.0) * kV2CathodeOhms;
    rout_p_ = 1.0 / (1.0 / kV2PlateOhms + 1.0 / r_into_plate);
    const double r_into_cathode = (ra + kV2PlateOhms) / (mu + 1.0);
    rout_k_ = 1.0 / (1.0 / kV2CathodeOhms + 1.0 / r_into_cathode);

    // V1's output resistance into the .033: its 220k against its own ra.
    TriodeCurrents c1;
    tube->eval(op_y1_[0], op_y1_[1], c1);
    // With the bypass the cathode is an AC ground, so V1's plate resistance
    // is ra alone.
    const double rout1 = 1.0 / (1.0 / kV1PlateOhms + c1.dip_dvpk);

    k1_.prepare(kV1CathodeOhms, kV1CathodeFarads, dt);
    c1_.prepare(kCoupling1Farads, kLeakOhms, rout1, dt);
    k1_.settle(vk1);
    c1_.settle(vp1);
    op_k1_j_ = k1_.j;
    op_c1_j_ = c1_.j;
    reset();
    return true;
}

void Preamp::reset() noexcept SONORA_RT {
    k1_.j = op_k1_j_;
    c1_.j = op_c1_j_;
    y1_[0] = op_y1_[0];
    y1_[1] = op_y1_[1];
    y2_[0] = op_y2_[0];
    y2_[1] = op_y2_[1];
    restarts_ = passes_ = samples_ = 0;
}

Preamp::Out Preamp::tick(double vd, double rth, const Coupler& ca, const Coupler& cb) noexcept SONORA_RT {
    ++samples_;
    // ---- V1 ----
    // Plate: 220k to 180 V, and the coupler's load (a vp + b).
    const double ap = c1_.a;
    const double bp = c1_.load_b();
    const double rpe = 1.0 / (1.0 / kV1PlateOhms + ap);
    const double gk = k1_.g;
    Port2 p1;
    p1.cg = vd + k1_.j / gk;
    p1.cp = rpe * (kRail180 / kV1PlateOhms - bp) + k1_.j / gk;
    p1.kgp = 1.0 / gk;
    p1.kgg = rth + 1.0 / gk;
    p1.kpp = rpe + 1.0 / gk;
    p1.kpg = 1.0 / gk;
    double ip = 0.0, ig = 0.0;
    int n = newton2(*tube_, p1, y1_[0], y1_[1], ip, ig);
    passes_ += static_cast<std::uint64_t>(n);
    if (n == 0 || !std::isfinite(ip) || !std::isfinite(ig)) {
        // A solve that fails restarts from the operating point rather
        // than carry a bad state forward.
        ++restarts_;
        y1_[0] = op_y1_[0];
        y1_[1] = op_y1_[1];
        ip = op_ip1_;
        ig = 0.0;
    }
    const double vk1 = (ip + ig - k1_.j) / gk;
    const double vp1 = rpe * (kRail180 / kV1PlateOhms - bp - ip);
    k1_.update(vk1);

    // ---- V2, the concertina ----
    const double apa = ca.a, bpa = ca.load_b();
    const double apb = cb.a, bpb = cb.load_b();
    const double rpe2 = 1.0 / (1.0 / kV2PlateOhms + apa);
    const double gk2 = 1.0 / kV2CathodeOhms + apb;
    Port2 p2;
    p2.cg = c1_.grid(vp1) + bpb / gk2;
    p2.cp = rpe2 * (kRail180 / kV2PlateOhms - bpa) + bpb / gk2;
    p2.kgp = 1.0 / gk2;
    p2.kgg = c1_.beta + 1.0 / gk2;
    p2.kpp = rpe2 + 1.0 / gk2;
    p2.kpg = 1.0 / gk2;
    double ip2 = 0.0, ig2 = 0.0;
    n = newton2(*tube_, p2, y2_[0], y2_[1], ip2, ig2);
    passes_ += static_cast<std::uint64_t>(n);
    if (n == 0 || !std::isfinite(ip2) || !std::isfinite(ig2)) {
        ++restarts_;
        y2_[0] = op_y2_[0];
        y2_[1] = op_y2_[1];
        ip2 = op_ip2_;
        ig2 = 0.0;
    }
    c1_.update(vp1, ig2);
    Out o;
    o.vk2 = (ip2 + ig2 - bpb) / gk2;
    o.vp2 = rpe2 * (kRail180 / kV2PlateOhms - bpa - ip2);
    return o;
}

}  // namespace sonora::dsp::as2a
