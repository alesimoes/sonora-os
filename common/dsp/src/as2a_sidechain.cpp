// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A side chain (as2a_sidechain.h): per sample, bounded arithmetic.
// Chain: pot and 470p, triode pair (table), coupling and HP switch, grid
// clamp, pentode with its slow screen and cathode states, the panel's DC
// block, then OptoCell. Control smoothing and every state flush are
// deterministic per sample, so the result does not depend on block size.
#include "sonora/dsp/as2a_sidechain.h"

#include <cmath>

#include "as2a_sidechain_tubes.h"
#include "sonora/dsp/math.h"

namespace sonora::dsp {

using namespace as2a_sc;

namespace {

// Two cascaded poles of 10 ms (same ~20 ms settling as one 20 ms pole), so the
// 128-frame automation steps of a host leave about 20 dB less ripple at the
// block rate: the zipper sweep of PEAK REDUCTION read -57.1 dBFS with one pole.
constexpr double kPotSmoothS = 0.010;
constexpr double kLampSmoothS = 0.010;
constexpr double kLampFullVolts = 150.0;  // the panel swing the lamp calls full
constexpr double kInputLimitV = 1.0e3;   // far past any node the audio path has
constexpr double kShuntMaxOhms = 1.0e9;
constexpr double kLimitOhms = 10e3;      // the Limit switch's resistor
constexpr double kSeriesOhms = 68e3;     // the audio path's 68k series and shunt
constexpr double kShuntOhms = 68e3;

// Subnormal states are slow on some cores and meaningless here: below 1e-30
// V (a nanovolt of nanovolts) a state is silence. Arithmetic, not an intrinsic.
inline double flush(double x) noexcept SONORA_RT { return std::fabs(x) < 1e-30 ? 0.0 : x; }

// Coefficients of a bilinear one-pole low-pass, y = a y1 + b (x + x1), with
// time constant tau at step dt.
inline void lowpass_coeffs(double tau, double dt, double& a, double& b) noexcept SONORA_RT {
    const double k = dt / (2.0 * tau);
    a = (1.0 - k) / (1.0 + k);
    b = k / (1.0 + k);
}

}  // namespace

double As2aSideChain::node_a_per_input(double rc, bool limit_closed) noexcept {
    const double rb = limit_closed ? rc : rc + kLimitOhms;
    const double rsh = 1.0 / (1.0 / kShuntOhms + 1.0 / rb);
    return rsh / (kSeriesOhms + rsh);
}

double As2aSideChain::node_b_per_input(double rc, bool limit_closed) noexcept {
    const double a = node_a_per_input(rc, limit_closed);
    return limit_closed ? a : a * rc / (rc + kLimitOhms);
}

double As2aSideChain::divider_gain_db(double rc, double dark, bool limit_closed) noexcept {
    const double g = node_b_per_input(rc < dark ? rc : dark, limit_closed);
    return 20.0 * std::log10(node_b_per_input(dark, limit_closed) / g);
}

double As2aSideChain::hp_corner_hz(bool hp_150) const noexcept {
    const double c = hp_150 ? kCoupleHpF : kCoupleF;
    return 1.0 / (kTwoPi * (kAmpRoutOhms + kGridLeakOhms) * c);
}

void As2aSideChain::prepare(double sample_rate, int /*max_block*/, const As2aSideChainConfig& cfg) {
    cfg_ = cfg;
    fs_ = sample_rate;
    dt_ = 1.0 / sample_rate;
    table_ = build_triode_table(cfg.wiring);
    table_min_ = -kTableSpanV;
    table_step_inv_ = (kTableSize - 1) / (2.0 * kTableSpanV);
    cell_.prepare(sample_rate, cfg.cell);
    dark_ohms_ = 1.0 / cfg.cell.dark_conductance;
    pos_coeff_ = 1.0 - std::exp(-dt_ / kPotSmoothS);
    lamp_coeff_ = 1.0 - std::exp(-dt_ / kLampSmoothS);
    lamp_full_ = cell_.light(kLampFullVolts);
    if (!(lamp_full_ > 0.0)) lamp_full_ = 1.0;
    const PentodeOp op = pentode_operating_point();
    vk_0_ = op.cathode_v;
    vg2_0_ = op.screen_v;
    vp_0_ = op.plate_v;
    // The panel's DC block, .022 into its assumed leakage.
    const double kd = dt_ / (2.0 * kPanelBlockOhms * kPanelBlockF);
    dc_a_ = (1.0 - kd) / (1.0 + kd);
    dc_b_ = 1.0 / (1.0 + kd);
    reset();
}

void As2aSideChain::update_coupling() noexcept {
    const double c = hp_150_ ? kCoupleHpF : kCoupleF;
    const double tau = (kAmpRoutOhms + kGridLeakOhms) * c;
    const double k = dt_ / (2.0 * tau);
    hp_a_ = (1.0 - k) / (1.0 + k);
    // The divider of the amplifier's output resistance against the leak.
    hp_b_ = kGridLeakOhms / (kGridLeakOhms + kAmpRoutOhms) / (1.0 + k);
}

void As2aSideChain::update_wiper() noexcept {
    const double rw = kPotOhms * share_ * (1.0 - share_);
    lowpass_coeffs((rw + kStopperOhms + kGridJoinOhms) * kWiperCapF, dt_, lp_a_, lp_b_);
}

void As2aSideChain::reset() noexcept {
    cell_.reset();
    pos_ = pos_mid_ = pos_target_;
    share_ = peak_reduction_share(pos_);
    update_wiper();
    update_coupling();
    lp_x1_ = lp_y1_ = hp_x1_ = hp_y1_ = 0.0;
    vg2_ = vc2_ = vg2_0_;
    vk_ = vk_0_;
    vp_ = vp_0_;
    // The block's input starts at the quiescent plate, so it opens at 0 V.
    dc_x1_ = vp_0_;
    dc_y1_ = 0.0;
    lamp_ = 0.0;
    probe_ = As2aSideChainProbe{};
    probe_.pentode_plate = vp_;
    probe_.screen = vg2_;
    probe_.cathode = vk_;
}

void As2aSideChain::set_peak_reduction(float p) noexcept {
    pos_target_ = !(p > 0.0f) ? 0.0f : (p > 1.0f ? 1.0f : p);
}

void As2aSideChain::snap_controls() noexcept {
    pos_ = pos_mid_ = pos_target_;
    share_ = peak_reduction_share(pos_);
    update_wiper();
}

void As2aSideChain::set_hp_150(bool on) noexcept {
    if (on == hp_150_) return;
    hp_150_ = on;
    update_coupling();
}

void As2aSideChain::set_limit_closed(bool closed) noexcept { limit_closed_ = closed; }

void As2aSideChain::update_pot() noexcept {
    const double target = pos_target_;
    if (pos_ == target && pos_mid_ == target) return;
    pos_mid_ += pos_coeff_ * (target - pos_mid_);
    pos_ += pos_coeff_ * (pos_mid_ - pos_);
    if (std::fabs(target - pos_mid_) < 1e-6 && std::fabs(target - pos_) < 1e-6) pos_ = pos_mid_ = target;
    share_ = peak_reduction_share(pos_);
    update_wiper();
}

double As2aSideChain::tabulate(double v) const noexcept {
    const double x = (v - table_min_) * table_step_inv_;
    const double top = static_cast<double>(kTableSize - 1);
    if (!(x > 0.0)) return table_.front();
    if (x >= top) return table_.back();
    const int i = static_cast<int>(x);
    const double f = x - i;
    return table_[i] + f * (table_[i + 1] - table_[i]);
}

void As2aSideChain::process(const float* in, float* shunt, int n, float* gr_db_out,
                            float* lamp_out) noexcept {
    const PentodeSet& pen = kPentode;
    for (int i = 0; i < n; ++i) {
        update_pot();
        double v = in[i];
        if (!std::isfinite(v)) v = 0.0;
        v = clamp(v, -kInputLimitV, kInputLimitV);
        if (cfg_.source == As2aSource::NodeB && !limit_closed_) {
            const double rc = 1.0 / cell_.conductance();
            v *= rc / (rc + kLimitOhms);
        }
        // Pot, 470p, stoppers: a low-pass whose pole moves with the wiper.
        const double x = v * share_;
        const double wiper = lp_a_ * lp_y1_ + lp_b_ * (x + lp_x1_);
        lp_x1_ = flush(x);
        lp_y1_ = flush(wiper);
        // The pair, then the coupling's high-pass; the grid conducts above
        // the clamp and the capacitor keeps the charge (blocking).
        const double plate = tabulate(wiper);
        double grid = hp_a_ * hp_y1_ + hp_b_ * (plate - hp_x1_);
        hp_x1_ = flush(plate);
        if (grid > kPentodeGridClampV) grid = kPentodeGridClampV;
        hp_y1_ = flush(grid);
        // The pentode: bounded plate solve, then the two slow states.
        const double vgk = grid - vk_;
        vg2_ = pentode_screen_node(vgk, vc2_, vg2_);
        const double core = pentode_core(vgk, vg2_);
        vp_ = pentode_plate(core, vp_);
        const double ig2 = pentode_screen_current(vgk, vg2_);
        const double ik = core * std::atan(vp_ / pen.kvb) + ig2;
        vc2_ += dt_ * (vg2_ - vc2_) / (kScreenSeriesOhms * kScreenF);
        vk_ = clamp(vk_ + dt_ * (ik - vk_ / kPentodeCathodeOhms) / kPentodeCathodeF, 0.0, 50.0);
        // The panel: DC block, then light and carriers.
        const double el = dc_a_ * dc_y1_ + dc_b_ * (vp_ - dc_x1_);
        dc_x1_ = vp_;
        dc_y1_ = flush(el);
        cell_.drive(el);
        const double g = cell_.conductance();
        double ohms = 1.0 / g;
        if (cfg_.parallel_ohms > 0.0) ohms = 1.0 / (g + 1.0 / cfg_.parallel_ohms);
        shunt[i] = static_cast<float>(ohms < kShuntMaxOhms ? ohms : kShuntMaxOhms);
        if (gr_db_out != nullptr) {
            const double r = 1.0 / g;
            gr_db_out[i] = static_cast<float>(r >= dark_ohms_ ? 0.0 : divider_gain_db(r, dark_ohms_, limit_closed_));
        }
        if (lamp_out != nullptr) {  // its smoothing runs only while it is read
            const double target = clamp(cell_.light(el) / lamp_full_, 0.0, 1.0);
            lamp_ = flush(lamp_ + lamp_coeff_ * (target - lamp_));
            lamp_out[i] = static_cast<float>(lamp_);
        }
    }
    // The probe is the block's last sample, for tests and the faceplate.
    probe_.wiper = lp_y1_;
    probe_.triode_plate = hp_x1_;
    probe_.pentode_grid = hp_y1_;
    probe_.pentode_plate = vp_;
    probe_.screen = vg2_;
    probe_.cathode = vk_;
    probe_.el_volts = dc_y1_;
}

}  // namespace sonora::dsp
