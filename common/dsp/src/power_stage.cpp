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
// The one unknown per sample is the magnetising current i. Flux, load voltage,
// primary current and both plate voltages follow from it, and
//   F(i) = ip(i) - (ia(va) - ib(vb)) / 2
// increases strictly with i, so a Newton step kept inside a bracket cannot
// leave the root. With the loop closed the tap's voltage follows from i too,
// and through the inverter's slopes the valves' grids: the feedback is
// negative, so F still increases, and the whole loop is this one equation. A
// cut-off that the loop crosses inside a sample is a bend in F, not a cliff
// between two solvers. The last step is taken along the slopes just worked
// out, for every quantity: the error is that step's square.
//
// Inductors and the core take a theta method, part of the new sample and the
// rest of the old. The usual part is kTheta. Both halves cut off force the
// current through the leakage and the coil, a kick of kilovolts; the trapezoid
// (0.5) then rings from sample to sample with nothing to damp it, and the
// valves switch with it. So a sample after a kick is backward Euler (1), which
// forgets the last voltage: the critical damping adjustment of J. R. Marti and
// J. Lin, IEEE Trans. Power Systems 4(2), 1989.
//
// Lagged by one sample, all of them slow against it: the reservoir, the shared
// cathode (with its capacitor) and the common-mode drop.
//
// Aliasing is the caller's: run it oversampled. It has no latency.
#include "sonora/dsp/power_stage.h"

#include <cmath>

#include "power_stage_solve.h"
#include "sonora/dsp/math.h"

namespace sonora::dsp {

namespace {

using namespace power_stage;

constexpr double kMaxPlateV = 3000.0;
constexpr double kMaxSag = 10.0;
constexpr double kTheta = 0.55;  // costs a series resistance (kTheta - 0.5) T w^2 L
// A bend of the primary's voltage over this in a sample is a kick.
constexpr double kKickV = 600.0;
// The last step, on the primary: a plate off by it and then corrected along its
// slope is wrong by (kTolV / 2 / kvb)^2, some 1e-5 of the current.
constexpr double kTolV = 1.0;
constexpr double kCornerV = 1e-3;
// A grid moved less than this since its valve was worked out follows the slope.
constexpr double kGridV = 0.05;
// A bend of the primary's voltage over this in a sample is a jump.
constexpr double kJumpV = 100.0;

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

struct State {
    // Companion history sources: coupling capacitors, tank.
    double h_coupling[2] = {};
    double h_cap = 0.0, h_ind = 0.0;
    // The load's branch: its current, and what of it goes through the eddy
    // inductance; that one's voltage, the leakage's and the coil's.
    double i_load = 0.0, i_eddy = 0.0, v_eddy = 0.0, v_leak = 0.0, v_coil = 0.0;
    double i_mag = 0.0, m = 0.0, m_irr = 0.0, psi = 0.0, e = 0.0;
    double e_before = 0.0, dpsi = 0.0;  // for the first guess
    bool kicked = false;
    double vk = 0.0, v_res = 0.0, i_plates = 0.0;
};

// The inductors' companions for one share of the new sample, theta: the new
// voltage is z (i - i_last) - old v_last.
struct Rule {
    double old = 1.0;          // (1 - theta) / theta
    double flux_rate = 0.0;    // 1 / (theta T)
    double z_leak = 0.0, z_coil = 0.0;
    double g_eddy = 0.0, r_eddy = 0.0;  // theta T / L, and with its resistance across it; 0: none
    double z_load = 1.0, y_load = 1.0;  // of the whole branch, and 1 / z_load
    double min_slope = 1.0;             // F's least
    double share = 1.0;  // of the magnetising node's voltage at the load, over the turns
};

// One half's grid and valve, worked out at an inverter's plate voltage.
struct Grid {
    double plate = 0.0;
    double vx = 0.0, dvx = 0.0;    // the node before the stoppers, and by the plate
    double ig = 0.0, dig = 0.0;    // per valve, by the plate
    double dvg = 0.0;              // the grid by the plate
    ValveAt valve;
};

// What the last solve() found: the state to commit and what the slopes need.
struct Trial {
    double vx[2] = {}, ig[2] = {};
    double drive_slope[2] = {};  // d(side's plate current) / d(its inverter plate)
    double i_mag = 0.0, m = 0.0, m_irr = 0.0, psi = 0.0, e = 0.0, dpsi = 0.0;
    double i_load = 0.0, i_eddy = 0.0, v_tank = 0.0, v_leak = 0.0, v_coil = 0.0, v_eddy = 0.0;
    double i_plates = 0.0, i_screens = 0.0;
    double de = 0.0, df = 1.0;  // d(e) / di and dF / di, the loop open
    bool valid = false;         // the last solve() was finite
};

}  // namespace

struct PowerStage::Impl {
    ValveLaw valve;
    CoreLaw core;
    double n_tubes = 1.0;
    double g_cap = 0.0, g_leak = 0.0, g_grid = 0.0, bias = 0.0, grid_drop = 1.0;
    double screen_share = 1.0;
    double g_cathode = 0.0, g_cathode_cap = 0.0;  // 1 / Rk, Ck / T
    Rule usual, damped;
    double ratio = 1.0;  // primary to secondary turns
    double r_winding = 0.0;
    // Leakage and speaker, referred to the primary.
    double g_cap_tank = 0.0, g_ind_tank = 0.0, r_tank = 0.0;
    double idle_v = 0.0, r_source = 0.0, res_step = 0.0;
    double r_sag = 0.0, v_open = 0.0, idle_current = 0.0;
    double rest_plate[2] = {};
    double rest_tube_a = 0.0;
    State rest, now;
    Trial trial;
    std::uint32_t max_iter = 0;
    std::uint64_t restarts = 0;
    bool ready = false;

    Grid grid(double plate, double h, double vk, double v_screen) const noexcept SONORA_RT {
        Grid g;
        g.plate = plate;
        const double num = g_cap * plate - h + g_leak * bias;
        double den = g_cap + g_leak, drop = 1.0;
        g.vx = num / den;
        if (g.vx > vk) {
            den += g_grid * n_tubes;
            g.vx = (num + g_grid * n_tubes * vk) / den;
            g.ig = g_grid * (g.vx - vk);
            g.dig = g_grid * g_cap / den;
            drop = grid_drop;
        }
        g.dvx = g_cap / den;
        g.dvg = g.dvx * drop;
        g.valve = valve.at((g.vx - vk) * drop, v_screen - vk);
        return g;
    }

    // The first guess at i: the primary's voltage where the loop is expected,
    // or on a parabola through the last samples.
    double first_guess(const Rule& r, const InverterDrive& d, double tap, double out_history) const noexcept SONORA_RT {
        const State& s = now;
        double e = 0.0;
        if (tap != 0.0) {
            e = -(d.at / tap + out_history) / r.share;
        } else {
            const double step = s.e - s.e_before;
            e = std::fabs(step) > kJumpV ? s.e : s.e + step;
        }
        const double psi = s.psi + (e + r.old * s.e) / r.flux_rate;
        const double i = s.i_mag + (psi - s.psi) / s.dpsi;
        // The core's own bend, by its law alone: a quarter of a whole step's
        // cost, and it saves one.
        const CoreAt c = core.at(s.i_mag, s.m, s.m_irr, i);
        return i - (c.psi - psi) / c.dpsi;
    }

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
            double unused = 0.0, va = idle_v;
            const ValveAt v = valve.at(bias - vk, v_screen - vk);
            ig2 = v.ig2;
            for (int i = 0; i < 40; ++i) {
                ip = v.scale * valve.knee(va - vk, unused);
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
        rest.dpsi = core.at(0.0, 0.0, 0.0, 0.0).dpsi;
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
    p.valve.build(s.device, s.screen_ohms.v);
    p.n_tubes = s.tubes_per_side;
    p.g_cap = 2.0 * s.coupling_f.v / t;
    p.g_leak = 1.0 / s.grid_leak_ohms.v;
    p.g_grid = 1.0 / (s.grid_current_ohms.v + s.grid_stop_ohms.v);
    p.grid_drop = s.grid_current_ohms.v * p.g_grid;
    p.bias = s.bias_v.v;
    if (s.cathode_ohms.v > 0.0) {
        p.g_cathode = 1.0 / s.cathode_ohms.v;
        p.g_cathode_cap = s.cathode_f.v / t;
    }

    const CoreParams& c = s.transformer.core;
    const double x = c.c * c.m_sat / (3.0 * c.a);
    const double chi0 = x / (1.0 - c.alpha * x);
    const double l_core = s.transformer.primary_h.v / (1.0 + chi0);
    p.core.build(c, l_core);
    const double two_over_t = 2.0 / t;

    const SpeakerLoad& l = s.load;
    const double n2 = s.transformer.plate_to_plate_ohms.v / l.nominal_ohms.v;
    p.ratio = std::sqrt(n2);
    p.r_winding = s.transformer.winding_ohms.v;
    const double w = kTwoPi * l.resonance_hz.v;
    const double r_es = l.r_coil.v * l.q_mechanical.v / l.q_electrical.v * n2;
    const double c_mes = l.q_electrical.v / (w * l.r_coil.v) / n2;
    const double l_ces = 1.0 / (w * w * c_mes);
    p.g_cap_tank = two_over_t * c_mes;
    p.g_ind_tank = 1.0 / (two_over_t * l_ces);
    p.r_tank = 1.0 / (1.0 / r_es + p.g_cap_tank + p.g_ind_tank);
    const auto rule = [&](double theta) {
        Rule r;
        r.old = (1.0 - theta) / theta;
        r.flux_rate = 1.0 / (theta * t);
        r.z_leak = r.flux_rate * s.transformer.leakage_h.v;
        r.z_coil = r.flux_rate * l.l_coil.v * n2;
        if (l.l_eddy.v > 0.0) {
            r.g_eddy = 1.0 / (r.flux_rate * l.l_eddy.v * n2);
            r.r_eddy = 1.0 / (1.0 / (l.r_eddy.v * n2) + r.g_eddy);
        }
        r.z_load = r.z_leak + l.r_coil.v * n2 + r.z_coil + p.r_tank + r.r_eddy;
        r.y_load = 1.0 / r.z_load;
        r.min_slope = 1.0 + r.flux_rate * l_core * r.y_load;
        r.share = (1.0 - r.z_leak * r.y_load) / p.ratio;
        return r;
    };
    p.usual = rule(kTheta);
    p.damped = rule(1.0);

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
    InverterDrive d;
    d.plate[0] = plate_a;
    d.plate[1] = plate_b;
    return solve(d, 0.0);
}

double PowerStage::solve(const InverterDrive& drive, double tap) noexcept SONORA_RT {
    Impl& p = *p_;
    if (!p.ready) return 0.0;
    const State& s = p.now;
    Trial& tr = p.trial;
    double plate[2];
    for (int h = 0; h < 2; ++h) {
        const double v = std::isfinite(drive.plate[h]) ? drive.plate[h] : p.rest_plate[h];
        plate[h] = clamp(v, -kMaxPlateV, kMaxPlateV);
    }

    // e = (psi(i) - psi_last) / (theta T) - old e_last = z_load i_load + e_history,
    // and the load's voltage is -(share e + out_history).
    const Rule& r = s.kicked ? p.damped : p.usual;
    const double h_leak = r.z_leak * s.i_load + r.old * s.v_leak, h_coil = r.z_coil * s.i_load + r.old * s.v_coil;
    const double h_eddy = s.i_eddy + r.old * r.g_eddy * s.v_eddy;
    const double e_tank = p.r_tank * (s.h_cap - s.h_ind);
    const double e_history = e_tank - h_coil - h_leak - r.r_eddy * h_eddy;
    const double out_history = (r.z_leak * r.y_load * e_history + h_leak) / p.ratio;
    const double v_top = s.v_res - 0.25 * p.r_winding * s.i_plates - s.vk;  // the common mode's drop taken off
    const double v_screen = p.screen_share * s.v_res;
    double i = p.first_guess(r, drive, tap, out_history), lo = 0.0, hi = 0.0;
    bool have_lo = false, have_hi = false;
    Grid grid[2];
    double out = 0.0, f_last = 0.0, step_last = 0.0, run = 2.0;
    std::uint32_t n = 0;
    for (;;) {
        ++n;
        const CoreAt c = p.core.at(s.i_mag, s.m, s.m_irr, i);
        const double e = r.flux_rate * (c.psi - s.psi) - r.old * s.e;
        const double i_load = (e - e_history) * r.y_load;
        const double i_primary = i + i_load;
        const double v = e + p.r_winding * i_primary;  // across the whole primary
        out = -(r.share * e + out_history);
        const double want = tap * out - drive.at, shift = clamp(want, -drive.reach, drive.reach);
        double at_plate[2], cur[2], by_plate[2], by_drive[2], scale[2];
        for (int h = 0; h < 2; ++h) {
            Grid& g = grid[h];
            at_plate[h] = tap != 0.0 ? clamp(plate[h] + drive.slope[h] * shift, -kMaxPlateV, kMaxPlateV) : plate[h];
            const double moved = at_plate[h] - g.plate;
            if (n == 1 || std::fabs(moved * g.dvg) > kGridV || (g.vx > s.vk) != (g.vx + moved * g.dvx > s.vk))
                g = p.grid(at_plate[h], s.h_coupling[h], s.vk, v_screen);
            double dknee = 0.0;
            const double knee = p.valve.knee(v_top + (h == 0 ? -0.5 : 0.5) * v, dknee);
            scale[h] = g.valve.scale + g.valve.dscale * g.dvg * (at_plate[h] - g.plate);
            cur[h] = p.n_tubes * scale[h] * knee;
            by_plate[h] = p.n_tubes * scale[h] * dknee;
            by_drive[h] = p.n_tubes * g.valve.dscale * g.dvg * knee;
        }
        const double f = i_primary - 0.5 * (cur[0] - cur[1]);
        const double de = r.flux_rate * c.dpsi;
        const double di_primary = 1.0 + de * r.y_load, dv = de + p.r_winding * di_primary;
        const double open = di_primary + 0.25 * (by_plate[0] + by_plate[1]) * dv;
        const double dshift = shift == want ? -tap * r.share * de : 0.0;
        double df = open - 0.5 * (by_drive[0] * drive.slope[0] - by_drive[1] * drive.slope[1]) * dshift;
        if (!(df > di_primary)) df = di_primary;  // a loop that is not negative

        const double step = f / df;
        const double step_v = std::fabs(step) * de;
        const bool there = step_v <= kTolV &&
                           std::fabs(step * dshift * drive.slope[0] * grid[0].dvg) <= kGridV &&
                           std::fabs(step * dshift * drive.slope[1] * grid[1].dvg) <= kGridV;
        if (there || n >= kMaxIterations) {
            const double di = there ? -step : 0.0;
            tr.i_mag = i + di;
            tr.m_irr = c.m_irr + c.dirr * di;
            tr.m = c.m + c.dm * di;
            tr.psi = c.psi + c.dpsi * di;
            tr.dpsi = c.dpsi;
            tr.e = e + de * di;
            tr.i_load = i_load + de * di * r.y_load;
            tr.v_tank = p.r_tank * tr.i_load + e_tank;
            tr.v_leak = r.z_leak * tr.i_load - h_leak;
            tr.v_coil = r.z_coil * tr.i_load - h_coil;
            tr.v_eddy = r.r_eddy * (tr.i_load - h_eddy);
            tr.i_eddy = r.g_eddy * tr.v_eddy + h_eddy;
            tr.i_plates = tr.i_screens = 0.0;
            for (int h = 0; h < 2; ++h) {
                const Grid& g = grid[h];
                const double by_shift = drive.slope[h] * dshift * di;
                const double moved = at_plate[h] - g.plate + by_shift;
                tr.vx[h] = g.vx + g.dvx * moved;
                tr.ig[h] = g.ig + g.dig * moved;
                tr.i_screens += p.n_tubes * (g.valve.ig2 + g.valve.dig2 * g.dvg * moved);
                tr.i_plates += cur[h] + by_plate[h] * (h == 0 ? -0.5 : 0.5) * dv * di + by_drive[h] * by_shift;
                tr.drive_slope[h] = by_drive[h];
            }
            tr.de = de;
            tr.df = open;
            out -= r.share * de * di;
            break;
        }
        if (f > 0.0) {
            hi = i;
            have_hi = true;
        } else {
            lo = i;
            have_lo = true;
        }
        double next = i - step;
        if (!have_lo || !have_hi) {
            if (tap == 0.0) {
                // F rises at least min_slope per ampere: the bracket's other end.
                (have_lo ? hi : lo) = i - f / r.min_slope;
                have_lo = have_hi = true;
            } else if (n > 2) {
                // A loop that regenerates (one half of the inverter cut off)
                // bends F down before it rises for good: longer steps get past.
                next = i - step * run;
                run *= 2.0;
            }
        }
        if (have_lo && have_hi) {
            // A conducting valve's plate at its cathode's voltage is the knee's
            // corner, flat on one side and steepest on the other: Newton goes
            // back and forth over it, but climbs from it without a miss.
            const bool stuck = f * f_last < 0.0 && std::fabs(step) > 0.5 * std::fabs(step_last);
            if (stuck || !(next > lo && next < hi)) {
                const double corner = i + ((scale[0] > scale[1] ? 2.0 : -2.0) * (v_top - kCornerV) - v) / dv;
                const double edge = 1e-3 * (hi - lo);
                next = corner > lo + edge && corner < hi - edge ? corner : 0.5 * (lo + hi);
            }
        }
        f_last = f;
        step_last = i - next;
        i = next;
    }
    if (n > p.max_iter) p.max_iter = n;
    tr.valid = std::isfinite(out) && std::isfinite(tr.psi) && std::isfinite(tr.v_tank) && std::isfinite(tr.vx[0]) &&
               std::isfinite(tr.vx[1]);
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
        const double i_cap = p.g_leak * (tr.vx[h] - p.bias) + p.n_tubes * tr.ig[h];
        s.h_coupling[h] += 2.0 * i_cap;
    }
    s.i_load = tr.i_load;
    s.i_eddy = tr.i_eddy;
    s.v_eddy = tr.v_eddy;
    s.v_leak = tr.v_leak;
    s.v_coil = tr.v_coil;
    s.h_ind += 2.0 * p.g_ind_tank * tr.v_tank;
    s.h_cap = 2.0 * p.g_cap_tank * tr.v_tank - s.h_cap;
    s.i_mag = tr.i_mag;
    s.m = tr.m;
    s.m_irr = tr.m_irr;
    s.psi = tr.psi;
    s.kicked = std::fabs(tr.e - 2.0 * s.e + s.e_before) > kKickV;
    s.e_before = s.e;
    s.e = tr.e;
    s.dpsi = tr.dpsi;
    s.i_plates = tr.i_plates;
    if (p.g_cathode > 0.0) {
        const double i_cathode = tr.i_plates + tr.i_screens + p.n_tubes * (tr.ig[0] + tr.ig[1]);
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
    return -tr.de * 0.5 * tr.drive_slope[0] / tr.df * (p.now.kicked ? p.damped : p.usual).share;
}

double PowerStage::slope_b() const noexcept SONORA_RT {
    const Impl& p = *p_;
    if (!p.ready) return 0.0;
    const Trial& tr = p.trial;
    return tr.de * 0.5 * tr.drive_slope[1] / tr.df * (p.now.kicked ? p.damped : p.usual).share;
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
