// SPDX-License-Identifier: GPL-3.0-or-later
//
// PowerStage and the power valves (ADR-0417 section 3): the valves against the
// data sheet points power_tubes.cpp names, and the stage's rest, polarity,
// slopes, speaker load, sag, bounds and determinism.
#include <cmath>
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
int polarity_and_slopes() {
    PowerStage st;
    CHECK(make(st, fixed_bias(), 192000.0));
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

int same_bits_after_copy_and_reset() {
    PowerStage a, b;
    CHECK(make(a, cathode_bias(), 96000.0));
    CHECK(make(b, cathode_bias(), 96000.0));
    double first[64];
    for (std::uint32_t i = 0; i < 64; ++i) first[i] = step(a, 30.0 * std::sin(0.1 * i));
    b.copy_state(a);
    for (std::uint32_t i = 0; i < 64; ++i) CHECK(step(a, 5.0) == step(b, 5.0));
    a.reset();
    for (std::uint32_t i = 0; i < 64; ++i) CHECK(step(a, 30.0 * std::sin(0.1 * i)) == first[i]);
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
    bad += polarity_and_slopes();
    bad += follows_the_load();
    bad += sags();
    bad += same_bits_after_copy_and_reset();
    bad += refuses();
    return bad == 0 ? 0 : 1;
}
