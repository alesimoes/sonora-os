// SPDX-License-Identifier: GPL-3.0-or-later
//
// PowerStage and the power valves (ADR-0417 section 3): the valves against the
// data sheet points power_tubes.cpp names, and the stage's rest, polarity,
// slopes, speaker load and its eddy branch, sag, bounds and determinism.
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>

#include "check.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/power_stage.h"
#include "sonora/dsp/power_tubes.h"

using namespace sonora::dsp;

namespace {

constexpr double kRest = 250.0;  // the inverter's plates at rest

PowerStageSpec fixed_bias() {
    PowerStageSpec s;
    s.device = tube_6l6gc().device;
    s.tubes_per_side = 2;
    s.coupling_f = assumed(47e-9);
    s.grid_leak_ohms = assumed(220e3);
    s.grid_stop_ohms = assumed(2.2e3);
    s.screen_ohms = assumed(100.0);
    s.grid_current_ohms = assumed(1.0e3);
    s.bias_v = assumed(-50.0);
    s.transformer.plate_to_plate_ohms = assumed(2200.0);
    s.transformer.primary_h = assumed(20.0);
    s.transformer.leakage_h = assumed(5e-3);
    s.transformer.winding_ohms = assumed(80.0);
    s.transformer.winding_f = assumed(1e-9);
    s.load = {assumed(16.0), assumed(12.0), assumed(0.8e-3), assumed(100.0), assumed(8.0), assumed(0.8)};
    s.rail = {assumed(460.0), assumed(455.0), assumed(120.0), assumed(100e-6)};
    s.feedback_tap = assumed(1.0);
    return s;
}

PowerStageSpec cathode_bias() {
    PowerStageSpec s = fixed_bias();
    s.device = tube_el84().device;
    s.screen_ohms = assumed(100.0);
    s.bias_v = assumed(0.0);
    s.cathode_ohms = assumed(50.0);
    s.cathode_f = assumed(250e-6);
    s.transformer.plate_to_plate_ohms = assumed(4000.0);
    s.rail = {assumed(320.0), assumed(315.0), assumed(200.0), assumed(32e-6)};
    return s;
}

// Nothing takes a stranded current but the solver's step: the hardest kick there is.
PowerStageSpec ideal_winding(PowerStageSpec s) {
    s.transformer.winding_f = assumed(0.0);
    return s;
}

PowerStageSpec eddy_load() {
    PowerStageSpec s = fixed_bias();
    s.load.l_coil = assumed(0.2e-3);
    s.load.l_eddy = assumed(1.0e-3);
    s.load.r_eddy = assumed(15.0);
    return s;
}

bool make(PowerStage& st, const PowerStageSpec& s, double rate) {
    const char* why = "";
    if (st.prepare(s, rate, kRest, kRest, &why)) return true;
    std::fprintf(stderr, "prepare: %s\n", why);
    return false;
}

double step(PowerStage& st, double drive) {
    const double out = st.solve(kRest - drive, kRest + drive);
    st.commit();
    return out;
}

// Peak of the load over the last half of `seconds` of an antiphase sine.
double sine_peak(PowerStage& st, double rate, double hz, double volts, double seconds) {
    const auto n = static_cast<std::uint32_t>(rate * seconds);
    double peak = 0.0;
    for (std::uint32_t i = 0; i < n; ++i) {
        const double y = step(st, volts * std::sin(kTwoPi * hz * i / rate));
        if (i >= n / 2 && std::fabs(y) > peak) peak = std::fabs(y);
    }
    return peak;
}

struct Point {
    double va, vg2, vg1, ip_ma, ig2_ma, ip_tol, ig2_tol;
};

int check_point(const PowerTube& t, const Point& p) {
    const PentodeCurrents c = pentode_currents(t.device, p.vg1, p.vg2, p.va);
    CHECK_LE(std::fabs(c.ip * 1000.0 / p.ip_ma - 1.0), p.ip_tol, "plate current error");
    CHECK_LE(std::fabs(c.ig2 * 1000.0 / p.ig2_ma - 1.0), p.ig2_tol, "screen current error");
    return 0;
}

int valves() {
    int bad = 0;
    bad += check_point(tube_6l6gc(), {250, 250, -14, 72, 5, 0.04, 0.02});
    bad += check_point(tube_6l6gc(), {350, 250, -18, 54, 2.5, 0.04, 0.02});
    bad += check_point(tube_el34(), {250, 250, -13.5, 100, 14.9, 0.03, 0.07});
    bad += check_point(tube_el34(), {420, 416, -38, 30, 4.4, 0.05, 0.19});
    bad += check_point(tube_el34(), {370, 371, -32, 35, 4.7, 0.08, 0.16});
    bad += check_point(tube_el84(), {250, 250, -7.3, 48, 5.5, 0.01, 0.01});
    bad += check_point(tube_kt88(), {250, 250, -15, 140, 3, 0.01, 0.48});
    bad += check_point(tube_kt88(), {400, 225, -16.5, 87, 4, 0.02, 0.33});
    return bad;
}

int rest_and_silence(const PowerStageSpec& s, double rate) {
    PowerStage st;
    CHECK(make(st, s, rate));
    CHECK(st.rest_current_per_tube() > 0.005 && st.rest_current_per_tube() < 0.08);
    for (std::uint32_t i = 0; i < 4800; ++i) CHECK(std::fabs(step(st, 0.0)) < 1e-6);
    CHECK_LE(std::fabs(st.rail_voltage() - s.rail.idle_v.v), 1e-3, "rail at rest");
    CHECK(st.restarts() == 0);
    return 0;
}

// In phase with plate_b, opposite to plate_a; the slopes are the solve's.
int polarity_and_slopes(const PowerStageSpec& s) {
    PowerStage st;
    CHECK(make(st, s, 192000.0));
    for (std::uint32_t i = 0; i < 20; ++i) step(st, 1.0);
    const double a = kRest - 2.0, b = kRest + 2.0, d = 0.05;
    CHECK(st.solve(a, b) > 0.0);
    const double up_a = st.solve(a + d, b), down_a = st.solve(a - d, b);
    const double up_b = st.solve(a, b + d), down_b = st.solve(a, b - d);
    st.solve(a, b);
    const double sa = st.slope_a(), sb = st.slope_b();
    CHECK(sa < 0.0 && sb > 0.0);
    CHECK_LE(std::fabs((up_a - down_a) / (2 * d) / sa - 1.0), 0.05, "slope a error");
    CHECK_LE(std::fabs((up_b - down_b) / (2 * d) / sb - 1.0), 0.05, "slope b error");
    return 0;
}

// Without feedback a pentode stage follows the speaker's impedance.
int follows_the_load() {
    PowerStage st;
    CHECK(make(st, fixed_bias(), 96000.0));
    const double at_resonance = sine_peak(st, 96000.0, 100.0, 1.0, 0.2);
    st.reset();
    const double mid = sine_peak(st, 96000.0, 400.0, 1.0, 0.1);
    st.reset();
    const double top = sine_peak(st, 96000.0, 5000.0, 1.0, 0.05);
    CHECK(at_resonance > 1.5 * mid);
    CHECK(top > 1.2 * mid);
    return 0;
}

// Z(s) of cab_load.h, written here because common/dsp cannot link the cabinet.
std::complex<double> impedance(const SpeakerLoad& l, double hz) {
    const std::complex<double> s(0.0, kTwoPi * hz);
    const double w = kTwoPi * l.resonance_hz.v;
    const double q = l.q_mechanical.v;
    std::complex<double> z = l.r_coil.v + s * l.l_coil.v;
    z += l.r_coil.v * q / l.q_electrical.v * (s * w / q) / (s * s + s * w / q + w * w);
    if (l.l_eddy.v > 0.0) z += s * l.l_eddy.v * l.r_eddy.v / (s * l.l_eddy.v + l.r_eddy.v);
    return z;
}

// The load's voltage phasor for a small sine, over 0.2 s after 0.4 s of settling.
bool phasor(const PowerStageSpec& s, double hz, std::complex<double>& out) {
    constexpr double kRate = 192000.0;  // the trapezoid's warping stays under 0.1 dB
    constexpr std::uint32_t kSettle = 76800, kWindow = 38400;
    PowerStage st;
    if (!make(st, s, kRate)) return false;
    out = 0.0;
    for (std::uint32_t i = 0; i < kSettle + kWindow; ++i) {
        const double phase = kTwoPi * hz * i / kRate;
        const double y = step(st, std::sin(phase));
        if (i >= kSettle) out += y * std::polar(1.0, -phase);
    }
    return true;
}

// The stage is a source behind an impedance, so 1 / V = a + b / Z. Two loads
// without the branch give a and b; the load with it must then draw V / |Z|.
int eddy_branch_follows_impedance() {
    PowerStageSpec s = eddy_load();
    s.transformer.primary_h = assumed(100.0);  // the core's own non-linearity out of the way
    PowerStageSpec low = s;
    low.load.l_coil = low.load.l_eddy = low.load.r_eddy = assumed(0.0);
    PowerStageSpec high = low;
    low.load.r_coil = assumed(8.0);
    high.load.r_coil = assumed(32.0);
    for (const double hz : {20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
        std::complex<double> v1, v2, v;
        CHECK(phasor(low, hz, v1) && phasor(high, hz, v2) && phasor(s, hz, v));
        const auto y1 = 1.0 / impedance(low.load, hz), y2 = 1.0 / impedance(high.load, hz);
        const auto b = (1.0 / v1 - 1.0 / v2) / (y1 - y2);
        const auto a = 1.0 / v1 - b * y1;
        const auto z = impedance(s.load, hz);
        const double got = std::abs(v / z), want = std::abs(1.0 / ((a + b / z) * z));
        CHECK_LE(std::fabs(20.0 * std::log10(got / want)), 0.2, "load current, dB");
    }
    return 0;
}

int sags() {
    const PowerStageSpec s = fixed_bias();
    PowerStage st;
    CHECK(make(st, s, 96000.0));
    sine_peak(st, 96000.0, 200.0, 60.0, 0.1);
    CHECK(st.rail_voltage() < s.rail.idle_v.v - 3.0);
    st.reset();
    st.set_sag(0.0);
    sine_peak(st, 96000.0, 200.0, 60.0, 0.05);
    CHECK_LE(std::fabs(st.rail_voltage() - s.rail.idle_v.v), 1e-9, "stiff rail");
    return 0;
}

int stays_bounded(const PowerStageSpec& s, double rate) {
    PowerStage st;
    CHECK(make(st, s, rate));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (std::uint32_t i = 0; i < 4000; ++i) {
        const double drive = (i / 100) % 2 == 0 ? 200.0 : -200.0;
        const double x = i % 997 == 0 ? nan : (i % 991 == 0 ? inf : drive);
        const double y = step(st, x);
        CHECK(std::isfinite(y) && std::fabs(y) < 500.0);
    }
    CHECK(st.restarts() == 0);
    CHECK(st.max_iterations_seen() <= PowerStage::kMaxIterations);
    return 0;
}

int same_bits_after_copy_and_reset(const PowerStageSpec& s) {
    PowerStage a, b;
    CHECK(make(a, s, 96000.0));
    CHECK(make(b, s, 96000.0));
    double first[64];
    for (std::uint32_t i = 0; i < 64; ++i) first[i] = step(a, 30.0 * std::sin(0.1 * i));
    b.copy_state(a);
    for (std::uint32_t i = 0; i < 64; ++i) CHECK(step(a, 5.0) == step(b, 5.0));
    a.reset();
    for (std::uint32_t i = 0; i < 64; ++i) CHECK(step(a, 30.0 * std::sin(0.1 * i)) == first[i]);
    return 0;
}

// Both halves cut off at once strand the current in the leakage and the coil.
// The trapezoid rings on that from sample to sample, for ever: the tap of a
// driven head alternated and its loop could not agree.
int a_kick_does_not_ring(const PowerStageSpec& s, double rate) {
    PowerStage st;
    CHECK(make(st, s, rate));
    for (std::uint32_t i = 0; i < 40; ++i) step(st, 60.0);
    double y[24];
    for (double& v : y) {
        v = st.solve(kRest - 200.0, kRest - 200.0);
        st.commit();
    }
    int turns = 0;
    for (std::uint32_t i = 4; i < 24; ++i) {
        const double now = y[i] - y[i - 1], last = y[i - 1] - y[i - 2];
        turns += now * last < 0.0 && std::fabs(now) > 0.5 && std::fabs(last) > 0.5;
    }
    CHECK_LE(turns, 2, "changes of direction after a kick");
    return 0;
}

// The load's peak after both halves are cut off at once.
int kick(const PowerStageSpec& s, double rate, double& peak) {
    PowerStage st;
    CHECK(make(st, s, rate));
    for (double t = 0.0; t < 400e-6; t += 1.0 / rate) step(st, 60.0);
    peak = 0.0;
    for (double t = 0.0; t < 100e-6; t += 1.0 / rate) {
        peak = std::fmax(peak, std::fabs(st.solve(kRest - 200.0, kRest - 200.0)));
        st.commit();
    }
    return 0;
}

// The kick is the current stranded in the leakage and the coil, going into the
// winding's capacitance: a voltage of the circuit. Without the capacitance it
// is L di/dt over one sample, twice as high at twice the rate.
int a_kick_is_the_circuits(const PowerStageSpec& s) {
    double slow = 0.0, fast = 0.0;
    CHECK(kick(s, 384000.0, slow) == 0 && kick(s, 1536000.0, fast) == 0);
    CHECK_LE(std::fabs(slow / fast - 1.0), 0.1, "kick at 384 kHz against 1.5 MHz");
    return 0;
}

// With the loop closed through straight lines, the answer is the one the open
// stage gives at the plates those lines have there.
int a_closed_loop_is_on_its_lines(const PowerStageSpec& s) {
    PowerStage st;
    CHECK(make(st, s, 96000.0));
    constexpr double kTap = 0.5;
    for (std::uint32_t i = 0; i < 400; ++i) {
        const double drive = 40.0 * std::sin(0.1 * i);
        InverterDrive d;
        d.plate[0] = kRest - drive;
        d.plate[1] = kRest + drive;
        d.slope[0] = 3.0;
        d.slope[1] = -3.0;
        d.reach = 1e3;
        const double out = st.solve(d, kTap);
        const double open = st.solve(d.plate[0] + d.slope[0] * kTap * out, d.plate[1] + d.slope[1] * kTap * out);
        CHECK_LE(std::fabs(open - out), 0.02, "closed loop against the open stage, V");
        CHECK(std::fabs(out) < std::fabs(st.solve(d.plate[0], d.plate[1])) + 0.02);
        st.solve(d, kTap);
        st.commit();
    }
    return 0;
}

int refuses() {
    PowerStage st;
    PowerStageSpec s = cathode_bias();
    s.cathode_f = assumed(0.0);
    const char* why = nullptr;
    CHECK(!st.prepare(s, 96000.0, kRest, kRest, &why));
    CHECK(why != nullptr);
    CHECK(st.solve(kRest, kRest) == 0.0);
    PowerStageSpec half = eddy_load();
    half.load.r_eddy = assumed(0.0);
    CHECK(!st.prepare(half, 96000.0, kRest, kRest, &why));
    PowerStageSpec wound = fixed_bias();
    wound.transformer.winding_f = assumed(-1e-9);
    CHECK(!st.prepare(wound, 96000.0, kRest, kRest, &why));
    return 0;
}

}  // namespace

int main() {
    int bad = valves();
    for (const double rate : {96000.0, 192000.0}) {
        bad += rest_and_silence(fixed_bias(), rate);
        bad += rest_and_silence(cathode_bias(), rate);
        bad += stays_bounded(fixed_bias(), rate);
        bad += stays_bounded(cathode_bias(), rate);
        if (dsp_quick()) break;
    }
    bad += polarity_and_slopes(fixed_bias());
    bad += polarity_and_slopes(eddy_load());
    bad += eddy_branch_follows_impedance();
    bad += follows_the_load();
    bad += sags();
    bad += same_bits_after_copy_and_reset(cathode_bias());
    bad += same_bits_after_copy_and_reset(eddy_load());
    for (const double rate : {96000.0, 192000.0}) {
        bad += a_kick_does_not_ring(ideal_winding(fixed_bias()), rate);
        bad += a_kick_does_not_ring(ideal_winding(eddy_load()), rate);
    }
    bad += a_kick_is_the_circuits(fixed_bias());
    bad += a_kick_is_the_circuits(cathode_bias());
    bad += a_closed_loop_is_on_its_lines(fixed_bias());
    bad += a_closed_loop_is_on_its_lines(cathode_bias());
    bad += refuses();
    return bad == 0 ? 0 : 1;
}
