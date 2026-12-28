// SPDX-License-Identifier: GPL-3.0-or-later
//
// The push-pull output stage (power_stage.h), solved one sample at a time.
// The circuit is the one the reference netlist writes (plugins/native/measure,
// spice_circuit.cpp): grid and screen resistors per valve, one grid leak per
// side, one cathode, a screen supply that follows the rail in its idle
// proportion, and behind the winding resistance the magnetising inductance in
// parallel with the leakage inductance and the speaker in series.
//
// SIGN. plate_a is the inverter's output 0, the plate of the driven side. The
// load follows the valves' plate A minus plate B, so it is opposite to plate_a
// and in phase with the inverter's input: fed back to the other side of the
// inverter it is negative feedback. slope_a() is negative, slope_b() positive.
//
// Grid side, per half. The coupling capacitor is a trapezoidal companion; a
// grid draws max(Vgk, 0) / grid_current_ohms through its stopper, so the node
// before the stoppers is piecewise linear in the grid's state and is solved
// without iteration. Screens: x = Vg2k solves x + Rs Ig2(x) = supply - Vk,
// convex and increasing, so Newton from above descends onto it.
//
// Transformer. With N turns across the whole primary the two halves' MMF is
// N (ia - ib) / 2, so ip = (ia - ib) / 2 is the plate-to-plate current. The
// halves are perfectly coupled for the common mode: it only drops across half
// the winding resistance (taken from the last sample).
//
// Core: Jiles-Atherton (D. C. Jiles and D. L. Atherton, J. Magn. Magn. Mater.
// 61, 1986; the irreversible update and its guard after Jiles, Thoelke and
// Devine, IEEE Trans. Magn. 28(1), 1992), in amperes as transformer.h writes
// it. primary_h is the small-signal inductance from rest, so the winding's
// inductance without the core is derived from it; CoreParams::l_core is not
// read here.
//
// Speaker: the lumped electrical equivalent of R. H. Small, "Direct-radiator
// loudspeaker system analysis", JAES 20(5), 1972: voice coil R and L in
// series with a parallel RLC standing for cone, suspension and box. A second
// inductance with a resistance across it, also in series, stands for the eddy
// currents in the pole piece (cab_load.h has the formula). Its companion is
// v = R' (i - h), h the inductor's trapezoidal history and R' the resistance in
// parallel with 2 L / T, so it adds to z_load and e_history and to nothing else.
//
// The one unknown per sample is the magnetising current i. Flux (trapezoid),
// load voltage, primary current and both plate voltages follow from it, and
//   F(i) = ip(i) - (ia(va) - ib(vb)) / 2
// increases strictly with i, so a Newton step kept inside a bracket cannot
// leave the root. The valves' grids do not depend on i.
//
// Lagged by one sample, all of them slow against it: the reservoir, the shared
// cathode (with its capacitor) and the common-mode drop.
//
// Aliasing is the caller's: run it oversampled. It has no latency.
#include "sonora/dsp/power_stage.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::dsp {

namespace {

constexpr double kMaxPlateV = 3000.0;
constexpr double kMaxSag = 10.0;
constexpr double kTolV = 1e-3;  // on the primary; under 0.1 mV on the load
constexpr std::uint32_t kScreenIterations = 8;
constexpr double kSlopeStepV = 1e-4;

bool positive(double v) noexcept { return v > 0.0 && std::isfinite(v); }
bool not_negative(double v) noexcept { return v >= 0.0 && std::isfinite(v); }

const char* check(const PowerStageSpec& s, double rate) noexcept {
    const PentodeDevice& d = s.device;
    const OutputTransformerSpec& t = s.transformer;
    const SpeakerLoad& l = s.load;
    const RailSpec& r = s.rail;
    if (!positive(rate)) return "power stage: sample rate";
    if (!positive(d.mu) || !positive(d.ex) || !positive(d.kg1) || !positive(d.kg2) || !positive(d.kp) ||
        !positive(d.kvb))
        return "power stage: valve parameters";
    if (s.tubes_per_side < 1) return "power stage: no valves";
    if (!positive(s.coupling_f.v) || !positive(s.grid_leak_ohms.v) || !not_negative(s.grid_stop_ohms.v) ||
        !not_negative(s.screen_ohms.v) || !positive(s.grid_current_ohms.v) || !std::isfinite(s.bias_v.v))
        return "power stage: grid or screen part";
    if (!not_negative(s.cathode_ohms.v) || (s.cathode_ohms.v > 0.0 && !positive(s.cathode_f.v)))
        return "power stage: a cathode resistor needs its capacitor";
    if (!positive(t.plate_to_plate_ohms.v) || !positive(t.primary_h.v) || !not_negative(t.leakage_h.v) ||
        !not_negative(t.winding_ohms.v))
        return "power stage: transformer";
    const CoreParams& c = t.core;
    if (!positive(c.m_sat) || !positive(c.a) || !positive(c.k) || !(c.c >= 0.0 && c.c < 1.0) ||
        !not_negative(c.alpha) || !(c.alpha * c.c * c.m_sat < 3.0 * c.a))
        return "power stage: core";
    if (!positive(l.nominal_ohms.v) || !positive(l.r_coil.v) || !not_negative(l.l_coil.v) ||
        !positive(l.resonance_hz.v) || !positive(l.q_mechanical.v) || !positive(l.q_electrical.v))
        return "power stage: speaker load";
    // Either part alone would be a short across the other: a mistake, not a load.
    if (!(positive(l.l_eddy.v) && positive(l.r_eddy.v)) && !(l.l_eddy.v == 0.0 && l.r_eddy.v == 0.0))
        return "power stage: speaker eddy branch";
    if (!positive(r.idle_v.v) || !positive(r.screen_idle_v.v) || !not_negative(r.source_ohms.v) ||
        !positive(r.reservoir_f.v))
        return "power stage: supply";
    return nullptr;
}

// One half's grids and screens at one instant: everything that does not depend
// on the transformer. Currents are per valve.
struct Grid {
    double vx = 0.0;                 // the node before the stoppers
    double dvx = 0.0;                // d(vx) / d(plate of the inverter)
    double vg1k = 0.0, dvg1k = 1.0;  // and d(vg1k) / d(vx)
    double scale = 0.0;              // Ip = scale * atan(Vpk / kvb)
    double ig = 0.0, ig2 = 0.0;
};

// Vg2k behind the screen resistor, from the open voltage v0 = supply - Vk.
double screen_voltage(const PentodeDevice& d, double r, double vg1k, double v0) noexcept SONORA_RT {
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
void valve(const PentodeDevice& d, double r_screen, double vg1k, double v0, double& scale,
           double& ig2) noexcept SONORA_RT {
    const double vg2k = screen_voltage(d, r_screen, vg1k, v0);
    // At Vpk = kvb the knee's atan is pi / 4.
    const PentodeCurrents c = pentode_currents(d, vg1k, vg2k, d.kvb);
    scale = c.ip * (4.0 / kPi);
    ig2 = c.ig2;
}

double plate_current(double scale, double kvb, double vpk, double& slope) noexcept SONORA_RT {
    slope = 0.0;
    if (!(vpk > 0.0)) return 0.0;
    const double q = vpk / kvb;
    slope = scale / (kvb * (1.0 + q * q));
    return scale * std::atan(q);
}

// The Langevin function and its derivative; the series where coth - 1/x cancels.
void langevin(double x, double& l, double& dl) noexcept SONORA_RT {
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
CoreAt core_at(const CoreParams& p, double l_core, double i_last, double m_last, double irr_last,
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

struct State {
    // Companion history sources: coupling caps, leakage, voice coil, tank.
    double h_coupling[2] = {};
    double h_leak = 0.0, h_coil = 0.0, h_eddy = 0.0, h_cap = 0.0, h_ind = 0.0;
    double i_mag = 0.0, m = 0.0, m_irr = 0.0, psi = 0.0, e = 0.0;
    double vk = 0.0, v_res = 0.0, i_plates = 0.0;
};

// What the last solve() found: the state to commit and what the slopes need.
struct Trial {
    Grid grid[2];
    double vpk[2] = {};
    double i_mag = 0.0, m = 0.0, m_irr = 0.0, psi = 0.0, e = 0.0;
    double i_load = 0.0, v_tank = 0.0;
    double i_plates = 0.0, i_screens = 0.0, i_grids = 0.0;
    double de = 0.0, df = 1.0;  // d(e) / di and dF / di
    bool valid = false;  // the last solve() was finite
};

}  // namespace

struct PowerStage::Impl {
    PentodeDevice device;
    CoreParams core;
    double n_tubes = 1.0;
    double g_cap = 0.0, g_leak = 0.0, g_grid = 0.0, bias = 0.0, grid_drop = 1.0;
    double r_screen = 0.0, screen_share = 1.0;
    double g_cathode = 0.0, g_cathode_cap = 0.0;  // 1 / Rk, Ck / T
    double l_core = 1.0, two_over_t = 0.0;
    double ratio = 1.0;  // primary to secondary turns
    double r_winding = 0.0;
    // Leakage and speaker, referred to the primary.
    double z_leak = 0.0, z_coil = 0.0, g_cap_tank = 0.0, g_ind_tank = 0.0, r_tank = 0.0, z_load = 1.0;
    double g_eddy = 0.0, r_eddy = 0.0;  // T / (2 L) and the companion's R'; 0: none
    double idle_v = 0.0, r_source = 0.0, res_step = 0.0;
    double r_sag = 0.0, v_open = 0.0, idle_current = 0.0;
    double rest_plate[2] = {};
    double rest_tube_a = 0.0;
    State rest, now;
    Trial trial;
    std::uint32_t max_iter = 0;
    std::uint64_t restarts = 0;
    bool ready = false;

    Grid grid(double v_plate, double h, double vk, double v_screen) const noexcept SONORA_RT {
        Grid g;
        const double num = g_cap * v_plate - h + g_leak * bias;
        double den = g_cap + g_leak;
        g.vx = num / den;
        if (g.vx > vk) {
            den += g_grid * n_tubes;
            g.vx = (num + g_grid * n_tubes * vk) / den;
            g.ig = g_grid * (g.vx - vk);
            g.dvg1k = grid_drop;
        }
        g.dvx = g_cap / den;
        g.vg1k = (g.vx - vk) * g.dvg1k;
        valve(device, r_screen, g.vg1k, v_screen - vk, g.scale, g.ig2);
        return g;
    }

    // d(side's plate current) / d(its inverter plate), by a difference on the
    // grid: the grid moves the screen through its resistor too.
    double drive_slope(const Grid& g, double vpk) const noexcept SONORA_RT {
        double scale = 0.0, ig2 = 0.0, unused = 0.0;
        valve(device, r_screen, g.vg1k + kSlopeStepV, screen_share * now.v_res - now.vk, scale, ig2);
        const double up = plate_current(scale, device.kvb, vpk, unused);
        const double here = plate_current(g.scale, device.kvb, vpk, unused);
        return n_tubes * (up - here) / kSlopeStepV * g.dvg1k * g.dvx;
    }

    // What the load's terminals get of the magnetising node's voltage, per unit
    // of turns: the rest drops on the leakage.
    double load_share() const noexcept SONORA_RT { return (z_load - z_leak) / (z_load * ratio); }

    void set_rest() noexcept SONORA_RT {
        now = rest;
        trial = Trial{};
    }

    bool find_rest(double rest_a, double rest_b) noexcept {
        rest_plate[0] = rest_a;
        rest_plate[1] = rest_b;
        const double v_screen = screen_share * idle_v;
        // Plate and screen current of one valve with the cathode at vk.
        double ip = 0.0, ig2 = 0.0;
        const auto at_vk = [&](double vk) noexcept {
            double scale = 0.0, unused = 0.0, va = idle_v;
            valve(device, r_screen, bias - vk, v_screen - vk, scale, ig2);
            for (int i = 0; i < 40; ++i) {
                ip = plate_current(scale, device.kvb, va - vk, unused);
                va = idle_v - 0.5 * r_winding * n_tubes * ip;
            }
            return 2.0 * n_tubes * (ip + ig2);
        };
        double vk = 0.0;
        if (g_cathode > 0.0) {
            // vk / Rk - I(vk) rises with vk.
            double lo = 0.0, hi = idle_v;
            for (int i = 0; i < 100; ++i) {
                vk = 0.5 * (lo + hi);
                if (vk * g_cathode > at_vk(vk)) hi = vk; else lo = vk;
            }
        }
        idle_current = at_vk(vk);
        rest_tube_a = ip;
        rest = State{};
        rest.vk = vk;
        rest.v_res = idle_v;
        rest.i_plates = 2.0 * n_tubes * ip;
        // Coupling capacitors charged: no current, the grids' node at its bias.
        rest.h_coupling[0] = g_cap * (rest_a - bias);
        rest.h_coupling[1] = g_cap * (rest_b - bias);
        return std::isfinite(idle_current) && std::isfinite(vk);
    }
};

PowerStage::PowerStage() : p_(std::make_unique<Impl>()) {}
PowerStage::~PowerStage() = default;
PowerStage::PowerStage(PowerStage&&) noexcept = default;
PowerStage& PowerStage::operator=(PowerStage&&) noexcept = default;

bool PowerStage::prepare(const PowerStageSpec& s, double sample_rate, double rest_a, double rest_b,
                         const char** error) {
    Impl& p = *p_;
    p = Impl{};
    const auto refuse = [error](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (const char* why = check(s, sample_rate)) return refuse(why);
    if (!std::isfinite(rest_a) || !std::isfinite(rest_b)) return refuse("power stage: inverter at rest");

    const double t = 1.0 / sample_rate;
    p.device = s.device;
    p.core = s.transformer.core;
    p.n_tubes = s.tubes_per_side;
    p.g_cap = 2.0 * s.coupling_f.v / t;
    p.g_leak = 1.0 / s.grid_leak_ohms.v;
    p.g_grid = 1.0 / (s.grid_current_ohms.v + s.grid_stop_ohms.v);
    p.grid_drop = s.grid_current_ohms.v * p.g_grid;
    p.bias = s.bias_v.v;
    p.r_screen = s.screen_ohms.v;
    if (s.cathode_ohms.v > 0.0) {
        p.g_cathode = 1.0 / s.cathode_ohms.v;
        p.g_cathode_cap = s.cathode_f.v / t;
    }

    const CoreParams& c = p.core;
    const double x = c.c * c.m_sat / (3.0 * c.a);
    const double chi0 = x / (1.0 - c.alpha * x);
    p.l_core = s.transformer.primary_h.v / (1.0 + chi0);
    p.two_over_t = 2.0 / t;

    const SpeakerLoad& l = s.load;
    const double n2 = s.transformer.plate_to_plate_ohms.v / l.nominal_ohms.v;
    p.ratio = std::sqrt(n2);
    p.r_winding = s.transformer.winding_ohms.v;
    p.z_leak = p.two_over_t * s.transformer.leakage_h.v;
    p.z_coil = p.two_over_t * l.l_coil.v * n2;
    const double w = kTwoPi * l.resonance_hz.v;
    const double r_es = l.r_coil.v * l.q_mechanical.v / l.q_electrical.v * n2;
    const double c_mes = l.q_electrical.v / (w * l.r_coil.v) / n2;
    const double l_ces = 1.0 / (w * w * c_mes);
    p.g_cap_tank = p.two_over_t * c_mes;
    p.g_ind_tank = 1.0 / (p.two_over_t * l_ces);
    p.r_tank = 1.0 / (1.0 / r_es + p.g_cap_tank + p.g_ind_tank);
    if (l.l_eddy.v > 0.0) {
        p.g_eddy = 1.0 / (p.two_over_t * l.l_eddy.v * n2);
        p.r_eddy = 1.0 / (1.0 / (l.r_eddy.v * n2) + p.g_eddy);
    }
    p.z_load = p.z_leak + l.r_coil.v * n2 + p.z_coil + p.r_tank + p.r_eddy;

    p.idle_v = s.rail.idle_v.v;
    p.screen_share = s.rail.screen_idle_v.v / s.rail.idle_v.v;
    p.r_source = s.rail.source_ohms.v;
    p.res_step = t / s.rail.reservoir_f.v;

    if (!p.find_rest(rest_a, rest_b)) return refuse("power stage: no operating point");
    if (!(p.rest_tube_a > 0.0)) return refuse("power stage: the valves draw nothing at rest");
    p.ready = true;
    set_sag(1.0);
    reset();
    return true;
}

void PowerStage::reset() noexcept SONORA_RT { p_->set_rest(); }

void PowerStage::set_sag(double multiple) noexcept SONORA_RT {
    Impl& p = *p_;
    if (!(multiple > 0.0)) multiple = 0.0;
    if (multiple > kMaxSag) multiple = kMaxSag;
    p.r_sag = p.r_source * multiple;
    // The open voltage that leaves the rail at idle_v whatever the multiple.
    p.v_open = p.idle_v + p.r_sag * p.idle_current;
}

double PowerStage::solve(double plate_a, double plate_b) noexcept SONORA_RT {
    Impl& p = *p_;
    if (!p.ready) return 0.0;
    const State& s = p.now;
    Trial& tr = p.trial;
    const double in[2] = {plate_a, plate_b};
    for (int h = 0; h < 2; ++h) {
        double v = std::isfinite(in[h]) ? in[h] : p.rest_plate[h];
        v = clamp(v, -kMaxPlateV, kMaxPlateV);
        tr.grid[h] = p.grid(v, s.h_coupling[h], s.vk, p.screen_share * s.v_res);
    }

    // e = (2 / T)(psi(i) - psi_last) - e_last = z_load i_load + e_history.
    const double e_tank = p.r_tank * (s.h_cap - s.h_ind);
    const double e_history = e_tank - s.h_coil - s.h_leak - p.r_eddy * s.h_eddy;
    const double v_cm = 0.25 * p.r_winding * s.i_plates;
    const double min_slope = 1.0 + p.two_over_t * p.l_core / p.z_load;
    double i = s.i_mag, lo = 0.0, hi = 0.0;
    bool have_lo = false, have_hi = false;
    std::uint32_t n = 0;
    for (;;) {
        ++n;
        const CoreAt c = core_at(p.core, p.l_core, s.i_mag, s.m, s.m_irr, i);
        const double e = p.two_over_t * (c.psi - s.psi) - s.e;
        const double i_load = (e - e_history) / p.z_load;
        const double i_primary = i + i_load;
        const double v = e + p.r_winding * i_primary;  // across the whole primary
        double cur[2], slope[2];
        for (int h = 0; h < 2; ++h) {
            tr.vpk[h] = s.v_res - v_cm + (h == 0 ? -0.5 : 0.5) * v - s.vk;
            cur[h] = p.n_tubes * plate_current(tr.grid[h].scale, p.device.kvb, tr.vpk[h], slope[h]);
            slope[h] *= p.n_tubes;
        }
        const double f = i_primary - 0.5 * (cur[0] - cur[1]);
        const double de = p.two_over_t * c.dpsi;
        const double di_primary = 1.0 + de / p.z_load;
        const double df = di_primary + 0.25 * (slope[0] + slope[1]) * (de + p.r_winding * di_primary);

        tr.i_mag = i;
        tr.m = c.m;
        tr.m_irr = c.m_irr;
        tr.psi = c.psi;
        tr.e = e;
        tr.i_load = i_load;
        tr.v_tank = p.r_tank * i_load + e_tank;
        tr.i_plates = cur[0] + cur[1];
        tr.de = de;
        tr.df = df;

        const double step = f / df;
        if (std::fabs(step) * de <= kTolV || n >= kMaxIterations) break;
        if (f > 0.0) {
            hi = i;
            have_hi = true;
        } else {
            lo = i;
            have_lo = true;
        }
        // F rises at least min_slope per ampere: the other end of the bracket.
        if (!have_lo) {
            lo = i - f / min_slope;
            have_lo = true;
        }
        if (!have_hi) {
            hi = i - f / min_slope;
            have_hi = true;
        }
        double next = i - step;
        if (!(next > lo && next < hi)) next = 0.5 * (lo + hi);
        i = next;
    }
    if (n > p.max_iter) p.max_iter = n;
    tr.i_screens = p.n_tubes * (tr.grid[0].ig2 + tr.grid[1].ig2);
    tr.i_grids = p.n_tubes * (tr.grid[0].ig + tr.grid[1].ig);
    const double v_leak = p.z_leak * tr.i_load - s.h_leak;
    const double out = -(tr.e - v_leak) / p.ratio;
    tr.valid = std::isfinite(out) && std::isfinite(tr.psi) && std::isfinite(tr.v_tank) &&
               std::isfinite(tr.grid[0].vx) && std::isfinite(tr.grid[1].vx);
    return tr.valid ? out : 0.0;
}

void PowerStage::commit() noexcept SONORA_RT {
    Impl& p = *p_;
    const Trial& tr = p.trial;
    if (!p.ready) return;
    if (!tr.valid) {
        ++p.restarts;
        p.set_rest();
        return;
    }
    State& s = p.now;
    for (int h = 0; h < 2; ++h) {
        // A capacitor's history moves by twice its current (h = g v + i).
        const double i_cap = p.g_leak * (tr.grid[h].vx - p.bias) + p.n_tubes * tr.grid[h].ig;
        s.h_coupling[h] += 2.0 * i_cap;
    }
    // Inductors in the load's branch: h' = 2 z i - h.
    s.h_coil = 2.0 * p.z_coil * tr.i_load - s.h_coil;
    s.h_leak = 2.0 * p.z_leak * tr.i_load - s.h_leak;
    s.h_eddy += 2.0 * p.g_eddy * p.r_eddy * (tr.i_load - s.h_eddy);
    s.h_ind += 2.0 * p.g_ind_tank * tr.v_tank;
    s.h_cap = 2.0 * p.g_cap_tank * tr.v_tank - s.h_cap;
    s.i_mag = tr.i_mag;
    s.m = tr.m;
    s.m_irr = tr.m_irr;
    s.psi = tr.psi;
    s.e = tr.e;
    s.i_plates = tr.i_plates;
    if (p.g_cathode > 0.0) {
        const double i_cathode = tr.i_plates + tr.i_screens + tr.i_grids;
        s.vk = (p.g_cathode_cap * s.vk + i_cathode) / (p.g_cathode_cap + p.g_cathode);
    }
    if (p.r_sag > 1e-6) {
        // Backward Euler on C dV/dt = (Vopen - V) / R - I.
        const double g = 1.0 / p.r_sag;
        s.v_res = (s.v_res + p.res_step * (p.v_open * g - tr.i_plates - tr.i_screens)) / (1.0 + p.res_step * g);
    } else {
        s.v_res = p.idle_v;
    }
}

double PowerStage::slope_a() const noexcept SONORA_RT {
    const Impl& p = *p_;
    if (!p.ready) return 0.0;
    const Trial& tr = p.trial;
    // dF/dVa = -(dIa/dVa) / 2, so di/dVa = dIa / (2 F'), and the load is -e.
    return -tr.de * 0.5 * p.drive_slope(tr.grid[0], tr.vpk[0]) / tr.df * p.load_share();
}

double PowerStage::slope_b() const noexcept SONORA_RT {
    const Impl& p = *p_;
    if (!p.ready) return 0.0;
    const Trial& tr = p.trial;
    return tr.de * 0.5 * p.drive_slope(tr.grid[1], tr.vpk[1]) / tr.df * p.load_share();
}

double PowerStage::rail_voltage() const noexcept { return p_->now.v_res; }
double PowerStage::rest_current_per_tube() const noexcept { return p_->rest_tube_a; }
std::uint32_t PowerStage::max_iterations_seen() const noexcept { return p_->max_iter; }
std::uint64_t PowerStage::restarts() const noexcept { return p_->restarts; }

void PowerStage::copy_state(const PowerStage& from) noexcept SONORA_RT {
    p_->now = from.p_->now;
    p_->trial = from.p_->trial;
}

}  // namespace sonora::dsp
