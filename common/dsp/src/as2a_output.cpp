// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/as2a_output.h"

#include <cmath>

#include "sonora/dsp/as2a_tubes.h"

namespace sonora::dsp::as2a {

bool PushPull::prepare(double dt, const TubeEval* tube, const Preamp& pre) {
    tube_ = tube;
    r_half_ = kReflectedLoadOhms / 4.0;
    // DC: both tubes alike, each carrying the centre-tap resistance twice
    // over (its own current and its twin's).
    op_ip_ = dc_plate_current(tube->dev, kRail220, 2.0 * kCentreTapOhms, kV3CathodeOhms, 0.0);
    if (!(op_ip_ > 0.0)) return false;
    const double vk = op_ip_ * kV3CathodeOhms;
    op_vp_ = kRail220 - 2.0 * kCentreTapOhms * op_ip_;
    op_y_[0] = op_y_[2] = -vk;
    op_y_[1] = op_y_[3] = op_vp_ - vk;

    TriodeCurrents c;
    tube->eval(op_y_[0], op_y_[1], c);
    rp_ = 1.0 / c.dip_dvpk;

    ka_.prepare(kV3CathodeOhms, kV3CathodeFarads, dt);
    kb_.prepare(kV3CathodeOhms, kV3CathodeFarads, dt);
    ka_.settle(vk);
    kb_.settle(vk);
    ca_.prepare(kCoupling2Farads, kLeakOhms, pre.plate_output_ohms(), dt);
    cb_.prepare(kCoupling2Farads, kLeakOhms, pre.cathode_output_ohms(), dt);
    ca_.settle(pre.v2_plate_volts());
    cb_.settle(pre.v2_cathode_volts());
    op_ka_j_ = ka_.j;
    op_ca_j_ = ca_.j;
    op_cb_j_ = cb_.j;

    // The core, with the tubes' plate resistance as its source.
    TransformerCircuit tc;
    tc.volts_per_unit = kT2VoltsPerUnit;
    tc.r_source = rp_;
    tc.r_load = r_half_;
    tc.v_rail_idle = 1.0e5;
    tc.v_knee = 40.0;
    tc.i_quiescent = 0.0;
    tc.r_supply = 0.0;
    tc.c_reservoir = 100e-6;
    if (!core_.prepare(1.0 / dt, 1, tc, t2_core(), 1)) return false;
    core_.set_sag(0.0);
    gv_ = core_.mid_band_transfer() * kT2VoltsPerUnit;
    inv_gv_ = 1.0 / gv_;
    sag_k_ = 1.0 - std::exp(-dt / (kSagOhms * kSagFarads));
    reset();
    return true;
}

void PushPull::reset() noexcept SONORA_RT {
    ka_.j = kb_.j = op_ka_j_;
    ca_.j = op_ca_j_;
    cb_.j = op_cb_j_;
    for (int i = 0; i < 4; ++i) y_[i] = op_y_[i];
    core_.reset();
    i_lp_ = 2.0 * op_ip_;
    last_ip_a_ = last_ip_b_ = op_ip_;
    restarts_ = passes_ = samples_ = 0;
}

double PushPull::tick(double vp2, double vk2) noexcept SONORA_RT {
    ++samples_;
    const double ga = ka_.g, gb = kb_.g;
    // The centre tap's supply sags slowly with the current the pair draws.
    const double vrail = kRail220 - kSagOhms * (i_lp_ - 2.0 * op_ip_);
    const double rct = kCentreTapOhms, rh = r_half_;
    Port4 p;
    p.c[0] = ca_.grid(vp2) + ka_.j / ga;
    p.c[1] = vrail + ka_.j / ga;
    p.c[2] = cb_.grid(vk2) + kb_.j / gb;
    p.c[3] = vrail + kb_.j / gb;
    p.k[0][0] = 1.0 / ga;
    p.k[0][1] = ca_.beta + 1.0 / ga;
    p.k[1][0] = rct + rh + 1.0 / ga;
    p.k[1][1] = 1.0 / ga;
    p.k[1][2] = rct - rh;
    p.k[2][2] = 1.0 / gb;
    p.k[2][3] = cb_.beta + 1.0 / gb;
    p.k[3][0] = rct - rh;
    p.k[3][2] = rct + rh + 1.0 / gb;
    p.k[3][3] = 1.0 / gb;
    double i[4] = {};
    const int n = newton4(*tube_, *tube_, p, y_, i);
    passes_ += static_cast<std::uint64_t>(n);
    if (n == 0 || !std::isfinite(i[0]) || !std::isfinite(i[1]) || !std::isfinite(i[2]) || !std::isfinite(i[3])) {
        ++restarts_;
        for (int q = 0; q < 4; ++q) y_[q] = op_y_[q];
        i[0] = i[2] = op_ip_;
        i[1] = i[3] = 0.0;
    }
    last_ip_a_ = i[0];
    last_ip_b_ = i[2];
    ka_.update((i[0] + i[1] - ka_.j) / ga);
    kb_.update((i[2] + i[3] - kb_.j) / gb);
    ca_.update(vp2, i[1]);
    cb_.update(vk2, i[3]);
    i_lp_ += sag_k_ * ((i[0] + i[2]) - i_lp_);

    // The resistive solution's plate swing through the iron (see the header).
    const double x_res = rh * (i[0] - i[2]);
    double in = x_res * inv_gv_;
    double out = 0.0;
    core_.tick(&in, &out);
    const double x = out * gv_;
    const double v = kT2SecondaryPerPlateVolt * x;
    return std::isfinite(v) ? v : 0.0;
}

}  // namespace sonora::dsp::as2a
