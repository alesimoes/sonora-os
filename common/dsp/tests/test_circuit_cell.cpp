// SPDX-License-Identifier: GPL-3.0-or-later
//
// CircuitCell against what is already known: an RC network's formula, the
// hand-written TriodeStage for the same circuit, and its own contract
// (solve() changes nothing, bounded work, refusals).
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>

#include "check.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"
#include "sonora/dsp/triode.h"

namespace {

using namespace sonora::dsp;

constexpr double kRate = 192000.0;

// TriodeStage's circuit as a parts list. With `feedback`, the cathode returns
// to the feedback source instead of ground.
CircuitSpec common_cathode(bool feedback = false) {
    const TriodeStageCircuit c;
    constexpr Node a = 3, g = 4, k = 5, p = 6, o = 7, b = 8;
    const Node low = feedback ? kFeedback : kGround;
    CircuitSpec s;
    s.name = "common cathode";
    const Part parts[] = {
        capacitor(kInput, a, assumed(c.c_in)),     resistor(a, kGround, assumed(c.r_leak)),
        resistor(a, g, assumed(c.r_grid)),         resistor(k, low, assumed(c.r_cathode)),
        capacitor(k, low, assumed(c.c_cathode)),   supply(b, assumed(c.supply_v)),
        resistor(b, p, assumed(c.r_plate)),        capacitor(p, o, assumed(c.c_out)),
        resistor(o, kGround, assumed(c.r_load)),
    };
    std::uint32_t n = 0;
    for (const Part& part : parts) s.part[n++] = part;
    s.triodes = 1;
    s.triode[0] = {g, p, k, {}};
    s.output[0] = o;
    return s;
}

// A coupling capacitor into a volume pot: no valve.
CircuitSpec volume() {
    CircuitSpec s;
    s.name = "volume";
    s.part[0] = capacitor(kInput, 3, assumed(22e-9));
    s.part[1] = pot(3, 4, kGround, assumed(1e6), 0, PotTaper::Log);
    s.output[0] = 4;
    return s;
}

int linear_network_matches_formula() {
    CircuitSpec s;
    s.part[0] = resistor(kInput, 3, assumed(10e3));
    s.part[1] = capacitor(3, kGround, assumed(10e-9));
    s.output[0] = 3;
    CircuitCell cell;
    const char* error = "";
    CHECK(cell.prepare(s, kRate, 0.0, nullptr, 0, &error));
    const double hz = 1000.0;
    const std::complex<double> want = 1.0 / std::complex<double>(1.0, kTwoPi * hz * 10e3 * 10e-9);
    CHECK_LE(std::abs(cell.small_signal(hz, 0) - want), 1e-9, "small signal error");
    double peak = 0.0, out = 0.0;
    for (int n = 0; n < 19200; ++n) {
        cell.solve(std::sin(kTwoPi * hz * n / kRate), 0.0, &out);
        cell.commit();
        if (n > 9600) peak = std::fmax(peak, std::fabs(out));
    }
    CHECK_LE(std::fabs(20.0 * std::log10(peak / std::abs(want))), 0.01, "sine level error, dB");
    CHECK(cell.max_iterations_seen() == 0);
    return 0;
}

int same_as_the_triode_stage() {
    CircuitCell cell;
    TriodeStage stage;
    const char* error = "";
    CHECK(cell.prepare(common_cathode(), kRate, 0.0, nullptr, 0, &error));
    CHECK(stage.prepare(kRate));
    CHECK_LE(std::fabs(cell.rest_voltage(6) - stage.op_voltage(TriodeStage::kP)), 1e-6, "plate at rest, V");
    CHECK_LE(std::fabs(cell.rest_voltage(5) - stage.op_voltage(TriodeStage::kK)), 1e-8, "cathode at rest, V");
    for (double hz : {20.0, 1000.0, 10000.0}) {
        double magnitude = 0.0, phase = 0.0;
        stage.small_signal_gain(hz, magnitude, phase);
        const std::complex<double> h = cell.small_signal(hz, 0);
        CHECK_LE(std::fabs(std::abs(h) / magnitude - 1.0), 1e-9, "small signal against the stage");
    }
    for (double amplitude : {0.01, 2.0, 20.0}) {
        cell.reset();
        stage.reset();
        double worst = 0.0;
        for (int n = 0; n < 4800; ++n) {
            const double in = amplitude * std::sin(kTwoPi * 1000.0 * n / kRate);
            double out = 0.0;
            cell.solve(in, 0.0, &out);
            cell.commit();
            worst = std::fmax(worst, std::fabs(out - stage.tick(in)));
        }
        CHECK_LE(worst, 2e-3, "difference from the stage, V");
    }
    CHECK(cell.restarts() == 0);
    return 0;
}

int bounded_and_finite_on_anything() {
    CircuitCell cell;
    const char* error = "";
    CHECK(cell.prepare(common_cathode(), kRate, 0.0, nullptr, 0, &error));
    double out = 0.0;
    for (int n = 0; n < 19200; ++n) {
        const double in = (n / 19) % 2 == 0 ? 63.0 : -63.0;
        cell.solve(in, 0.0, &out);
        cell.commit();
        CHECK(std::isfinite(out));
    }
    CHECK(cell.restarts() == 0);
    CHECK(cell.max_iterations_seen() <= CircuitCell::kMaxIterations);
    const double bad[] = {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 1e300};
    for (double in : bad) {
        cell.solve(in, in, &out);
        cell.commit();
        CHECK(std::isfinite(out));
    }
    // And silence from reset is rest, to the bit.
    cell.reset();
    for (int n = 0; n < 100; ++n) {
        cell.solve(0.0, 0.0, &out);
        cell.commit();
        CHECK(out == cell.rest_voltage(7));
    }
    return 0;
}

int solve_changes_nothing() {
    CircuitCell cell, twin;
    const char* error = "";
    CHECK(cell.prepare(common_cathode(), kRate, 0.0, nullptr, 0, &error));
    CHECK(twin.prepare(common_cathode(), kRate, 0.0, nullptr, 0, &error));
    double a = 0.0, b = 0.0;
    for (int n = 0; n < 1000; ++n) {
        const double in = 3.0 * std::sin(0.05 * n);
        cell.solve(-10.0, 0.0, &a);  // a trial the loop throws away
        cell.solve(in, 0.0, &a);
        cell.commit();
        twin.solve(in, 0.0, &b);
        twin.commit();
        CHECK(a == b);
    }
    CircuitCell copy;
    CHECK(copy.prepare(common_cathode(), kRate, 0.0, nullptr, 0, &error));
    copy.copy_state(cell);
    cell.solve(1.0, 0.0, &a);
    copy.solve(1.0, 0.0, &b);
    CHECK(a == b);
    return 0;
}

int feedback_slope_is_the_derivative() {
    CircuitCell cell;
    const char* error = "";
    CHECK(cell.prepare(common_cathode(true), kRate, 0.0, nullptr, 0, &error));
    double out = 0.0;
    for (int n = 0; n < 500; ++n) {
        cell.solve(std::sin(0.05 * n), 0.0, &out);
        cell.commit();
    }
    constexpr double h = 0.01;
    double up = 0.0, down = 0.0;
    cell.solve(0.5, h, &up);
    cell.solve(0.5, -h, &down);
    cell.solve(0.5, 0.0, &out);
    const double want = (up - down) / (2.0 * h);
    CHECK(std::fabs(want) > 0.1);
    CHECK_LE(std::fabs(cell.feedback_slope(0) / want - 1.0), 1e-2, "feedback slope error");
    return 0;
}

int a_pot_moves_the_level() {
    CircuitCell cell;
    const char* error = "";
    double controls[1] = {1.0};
    CHECK(cell.prepare(volume(), kRate, 200.0, controls, 1, &error));
    CHECK(cell.rest_voltage(4) == 0.0);
    const double full = std::abs(cell.small_signal(1000.0, 0));
    controls[0] = 0.5;
    cell.set_controls(controls);
    const double noon = std::abs(cell.small_signal(1000.0, 0));
    CHECK_LE(std::fabs(noon / full - tone_stack_log_taper(0.5)), 1e-3, "taper at noon");
    // From rest with the source at its rest voltage, the blocked DC stays out.
    double out = 0.0;
    cell.solve(200.0, 0.0, &out);
    CHECK(out == 0.0);
    return 0;
}

// A gain stage and the follower it drives, in one cell.
int direct_coupled_pair() {
    CircuitSpec s = common_cathode();
    constexpr Node p = 6, b = 8, cathode = 9;
    s.part[9] = resistor(cathode, kGround, assumed(100e3));
    s.triodes = 2;
    s.triode[1] = {p, b, cathode, {}};
    s.outputs = 2;
    s.output[1] = cathode;
    CircuitCell cell;
    const char* error = "";
    CHECK(cell.prepare(s, kRate, 0.0, nullptr, 0, &error));
    CHECK_LE(std::fabs(cell.rest_voltage(cathode) - cell.rest_voltage(p)), 5.0, "follower above the plate, V");
    double out[2] = {};
    for (int n = 0; n < 19200; ++n) {
        cell.solve(30.0 * std::sin(kTwoPi * 1000.0 * n / kRate), 0.0, out);
        cell.commit();
        CHECK(std::isfinite(out[0]) && std::isfinite(out[1]));
    }
    CHECK(cell.restarts() == 0);
    return 0;
}

int refusals_say_why() {
    CircuitCell cell;
    const char* error = nullptr;
    CircuitSpec floating = common_cathode();
    floating.triode[0].grid = 10;
    CHECK(!cell.prepare(floating, kRate, 0.0, nullptr, 0, &error));
    CHECK(error != nullptr);
    error = nullptr;
    CHECK(!cell.prepare(volume(), kRate, 0.0, nullptr, 0, &error));  // no control 0
    CHECK(error != nullptr);
    error = nullptr;
    CircuitSpec far = common_cathode();
    far.part[0].b = kMaxNodes;
    CHECK(!cell.prepare(far, kRate, 0.0, nullptr, 0, &error));
    CHECK(error != nullptr);
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += linear_network_matches_formula();
    failures += same_as_the_triode_stage();
    failures += bounded_and_finite_on_anything();
    failures += solve_changes_nothing();
    failures += feedback_slope_is_the_derivative();
    failures += a_pot_moves_the_level();
    failures += direct_coupled_pair();
    failures += refusals_say_why();
    if (failures == 0) std::puts("circuit_cell: ok");
    return failures == 0 ? 0 : 1;
}
