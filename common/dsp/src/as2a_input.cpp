// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/as2a_input.h"

#include <cmath>

#include "sonora/dsp/as2a_tubes.h"
#include "sonora/dsp/math.h"

namespace sonora::dsp::as2a {

void InputNetwork::prepare(double dt) {
    dt_ = dt;
    a_hp_ = 1.0 - std::exp(-kTwoPi * kT1HighPassHz * dt);
    a_lp_ = 1.0 - std::exp(-kTwoPi * kT1LowPassHz * dt);
    a_limit_ = 1.0 - std::exp(-dt / kLimitSmoothSeconds);
    reset();
}

void InputNetwork::snap_limit() noexcept SONORA_RT { limit_pos_ = limit_target_; }

void InputNetwork::reset() noexcept SONORA_RT {
    mag_lp_ = lp_state_ = 0.0;
    miller_y_ = 0.0;
    miller_tau_key_ = -1.0;
    miller_a_ = 1.0;
    snap_limit();
}

InputNetwork::Front InputNetwork::front(double v_primary, double shunt_ohms) noexcept SONORA_RT {
    // T1: the magnetising high-pass (input minus its one-pole low-pass),
    // then the leakage low-pass.
    mag_lp_ += a_hp_ * (v_primary - mag_lp_);
    lp_state_ += a_lp_ * ((v_primary - mag_lp_) - lp_state_);
    const double vs = kT1Ratio * lp_state_;

    limit_pos_ += a_limit_ * (limit_target_ - limit_pos_);
    const double r10 = kLimitOhms * limit_pos_;
    if (!(shunt_ohms >= kCellMinOhms)) shunt_ohms = kCellMinOhms;  // also catches NaN
    if (shunt_ohms > 1.0e9) shunt_ohms = 1.0e9;
    const double rb = 1.0 / (1.0 / kGridLeakOhms + 1.0 / shunt_ohms);
    const double rs = kPadSeriesOhms + r10;
    const double inv = 1.0 / (rs + rb);
    Front f;
    f.rth = rs * rb * inv;
    f.vd_open = vs * rb * inv;
    f.node_a = vs * (r10 + rb) * inv;
    return f;
}

double InputNetwork::node_a(double v_primary, double shunt_ohms) noexcept SONORA_RT {
    return front(v_primary, shunt_ohms).node_a;
}

InputNetwork::Drive InputNetwork::tick(double v_primary, double shunt_ohms) noexcept SONORA_RT {
    const Front f = front(v_primary, shunt_ohms);
    Drive d;
    d.rth = f.rth;
    d.node_a = f.node_a;
    const double vd_open = f.vd_open;

    // The Miller pole. Its coefficient is refreshed when Rth has moved by
    // more than a part in a thousand: the exp is the dearest thing here.
    if (!(std::fabs(d.rth - miller_tau_key_) <= 1e-3 * d.rth)) {
        miller_tau_key_ = d.rth;
        miller_a_ = 1.0 - std::exp(-dt_ / (d.rth * kV1MillerFarads));
    }
    miller_y_ += miller_a_ * (vd_open - miller_y_);
    d.vd = miller_y_;
    return d;
}

}  // namespace sonora::dsp::as2a
