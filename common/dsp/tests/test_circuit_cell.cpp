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

// An amplifier that feeds back -`share` of the cell's output, held within
// `most` volts: a law with a corner, as a power stage's is.
class Amplified final : public FeedbackPath {
public:
    Amplified(double rest, double share, double most) : rest_(rest), share_(share), most_(most) {}
    double at(double out) const { return clamp(-share_ * (out - rest_), -most_, most_); }
    double close(const double* out, const double* slope, double f, double reach) noexcept SONORA_RT override {
        // out + slope (g - f) = the line; g on it by bisection, the law falls.
        double lo = -2.0 * most_, hi = 2.0 * most_;
        for (int i = 0; i < 60; ++i) {
            const double g = 0.5 * (lo + hi);
            (at(out[0] + slope[0] * clamp(g - f, -reach, reach)) > g ? lo : hi) = g;
        }
        return 0.5 * (lo + hi);
    }
    double gain(const double* slope) const noexcept SONORA_RT override { return -share_ * slope[0]; }

private:
    double rest_, share_, most_;
};

// solve_loop() finds the feedback at which solve() and the path agree.
int a_loop_agrees_with_its_path() {
    CircuitCell cell;
    const char* error = "";
    CHECK(cell.prepare(common_cathode(true), kRate, 0.0, nullptr, 0, &error));
    double rest = 0.0;
    cell.solve(0.0, 0.0, &rest);
    Amplified path(rest, 0.3, 4.0);
    double guess = 0.0;
    for (int n = 0; n < 4000; ++n) {
        const double in = 6.0 * std::sin(0.02 * n) + (n % 500 == 0 ? 20.0 : 0.0);
        double out = 0.0, open = 0.0;
        CHECK(cell.solve_loop(in, guess, path, &out));
        CHECK(cell.last_iterations() <= CircuitCell::kMaxLoopIterations);
        const double f = path.at(out);
        cell.solve(in, f, &open);
        CHECK_LE(std::fabs(open - out), 0.02, "closed loop against the open cell, V");
        CHECK(cell.solve_loop(in, guess, path, &out));
        cell.commit();
        guess = f;
    }
    CHECK(cell.restarts() == 0);
    return 0;
}

// The loop's own last bits are not a signal.
int a_loop_at_rest_stays_at_rest() {
    CircuitCell cell;
    const char* error = "";
    CHECK(cell.prepare(common_cathode(true), kRate, 0.0, nullptr, 0, &error));
    double rest = 0.0, out = 0.0;
    cell.solve(0.0, 0.0, &rest);
    Amplified path(rest + 1e-6, 0.3, 4.0);
    for (int n = 0; n < 100; ++n) {
        CHECK(cell.solve_loop(0.0, 0.0, path, &out));
        cell.commit();
        CHECK(out == rest && cell.at_rest());
    }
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

// A gain pot into the grid: the grid's own current through the pot moves the
// bias, so the plate's rest follows the knob.
CircuitSpec gain_stage(double cathode_ohms = 1.5e3) {
    constexpr Node top = 3, g = 4, p = 5, k = 6, b = 7;
    CircuitSpec s;
    s.name = "gain stage";
    const Part parts[] = {
        capacitor(kInput, top, assumed(22e-9)), pot(top, g, kGround, assumed(1e6), 0, PotTaper::Linear),
        supply(b, assumed(300.0)),              resistor(b, p, assumed(100e3)),
        resistor(k, kGround, assumed(cathode_ohms)), capacitor(k, kGround, assumed(1e-6)),
    };
    std::uint32_t n = 0;
    for (const Part& part : parts) s.part[n++] = part;
    s.triodes = 1;
    s.triode[0] = {g, p, k, {}};
    s.output[0] = p;
    return s;
}

// The second cell of a direct-coupled chain: its rest is its input's.
CircuitSpec divider() {
    CircuitSpec s;
    s.name = "divider";
    s.part[0] = resistor(kInput, 3, assumed(100e3));
    s.part[1] = resistor(3, kGround, assumed(100e3));
    s.part[2] = capacitor(3, kGround, assumed(1e-9));
    s.output[0] = 3;
    return s;
}

// The click of a gain knob off noon: silence through a chain must stay at
// rest, to the bit, after a move at rest and after one while playing.
int a_moved_rest_goes_down_the_chain() {
    CircuitCell first, second;
    const char* error = "";
    double controls[1] = {0.5};
    CHECK(first.prepare(gain_stage(), kRate, 0.0, controls, 1, &error));
    const double noon = first.rest_voltage(5);
    CHECK(second.prepare(divider(), kRate, noon, nullptr, 0, &error));
    const auto silent = [&]() {
        double a = 0.0, b = 0.0, worst = 0.0;
        for (int n = 0; n < 1000; ++n) {
            first.solve(0.0, 0.0, &a);
            first.commit();
            second.solve(a, 0.0, &b);
            second.commit();
            worst = std::fmax(worst, std::fabs(b - second.rest_voltage(3)));
        }
        return worst;
    };
    controls[0] = 1.0;
    first.set_controls(controls);
    const double full = first.rest_voltage(5);
    CHECK(std::fabs(full - noon) > 1e-3);  // else this tests nothing
    CHECK(silent() > 1e-4);                // the click, when the rest is not passed on
    second.set_rest_input(full);
    second.reset();
    CHECK_LE(std::fabs(second.rest_voltage(3) - 0.5 * full), 1e-9, "rest follows the input's, V");
    CHECK(silent() == 0.0);
    CHECK(first.at_rest() && second.at_rest());

    // Moved while playing: the charge stays, and reset() finds the new rest.
    double out = 0.0;
    for (int n = 0; n < 200; ++n) {
        first.solve(std::sin(0.05 * n), 0.0, &out);
        first.commit();
    }
    CHECK(!first.at_rest());
    controls[0] = 0.5;
    first.set_controls(controls);
    first.reset();
    CHECK_LE(std::fabs(first.rest_voltage(5) - noon), 1e-6, "back to noon, V");
    second.set_rest_input(first.rest_voltage(5));
    second.reset();
    CHECK(silent() == 0.0);
    return 0;
}

// Two cells prepared from one pool, one copied from the other after its pot
// moved, are the same cell: matrices and operating point too.
int a_copy_takes_the_pots() {
    CircuitCell cell, copy;
    ValveTables tables;
    const char* error = "";
    double controls[1] = {0.5};
    CHECK(cell.prepare(gain_stage(), kRate, 0.0, controls, 1, &error, &tables));
    CHECK(copy.prepare(gain_stage(), kRate, 0.0, controls, 1, &error, &tables));
    double a = 0.0, b = 0.0;
    for (int n = 0; n < 500; ++n) {
        if (n == 100) {
            controls[0] = 0.9;
            cell.set_controls(controls);
        }
        cell.solve(std::sin(0.05 * n), 0.0, &a);
        cell.commit();
    }
    copy.copy_state(cell);
    for (int n = 0; n < 500; ++n) {
        cell.solve(std::sin(0.03 * n), 0.0, &a);
        cell.commit();
        copy.solve(std::sin(0.03 * n), 0.0, &b);
        copy.commit();
        CHECK(a == b);
    }
    cell.reset();
    copy.reset();
    CHECK(cell.rest_voltage(5) == copy.rest_voltage(5));
    return 0;
}

// A follower coming out of deep cut-off: Newton used to go round between
// cut-off and grid current until the bound, and the cell restarted, a click.
int a_follower_recovers_from_cut_off() {
    constexpr Node a = 3, g = 4, p = 5, k = 6, b = 7, cathode = 8, load = 9;
    struct Case {
        double r_follower, r_load, c_load, w, amplitude;  // w 0: steps
    };
    // All restarted before the grid's step was limited, and the last one still
    // did with the limit at +1 V instead of 0.
    const Case cases[] = {{100e3, 10e3, 1e-6, 0.0, 20.0},
                          {220e3, 47e3, 100e-9, 0.0, 60.0},
                          {220e3, 47e3, 22e-9, 0.2, 60.0},
                          {100e3, 10e3, 1e-6, 0.05, 200.0},
                          {220e3, 1e3, 680e-12, 0.2, 5.0}};
    for (const Case& c : cases) {
        const Part parts[] = {
            capacitor(kInput, a, assumed(22e-9)), resistor(a, kGround, assumed(1e6)),
            resistor(a, g, assumed(470e3)),       supply(b, assumed(400.0)),
            resistor(b, p, assumed(220e3)),       resistor(k, kGround, assumed(1.8e3)),
            capacitor(k, kGround, assumed(1e-6)), resistor(cathode, kGround, assumed(c.r_follower)),
            resistor(cathode, load, assumed(c.r_load)), capacitor(load, kGround, assumed(c.c_load)),
        };
        CircuitSpec s;
        std::uint32_t used = 0;
        for (const Part& part : parts) s.part[used++] = part;
        s.triodes = 2;
        s.triode[0] = {g, p, k, {}};
        s.triode[1] = {p, b, cathode, {}};
        s.output[0] = cathode;
        CircuitCell cell;
        const char* error = "";
        CHECK(cell.prepare(s, 96000.0, 0.0, nullptr, 0, &error));
        double out = 0.0;
        for (int n = 0; n < 20000; ++n) {
            const double step = ((n / 37) % 2 != 0 ? 1.0 : -1.0) * ((n / 37) % 11) / 11.0;
            cell.solve(c.amplitude * (c.w > 0.0 ? std::sin(c.w * n) : step), 0.0, &out);
            cell.commit();
            CHECK(std::isfinite(out));
        }
        CHECK(cell.restarts() == 0);
    }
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
    failures += a_loop_agrees_with_its_path();
    failures += a_loop_at_rest_stays_at_rest();
    failures += a_pot_moves_the_level();
    failures += direct_coupled_pair();
    failures += a_moved_rest_goes_down_the_chain();
    failures += a_copy_takes_the_pots();
    failures += a_follower_recovers_from_cut_off();
    failures += refusals_say_why();
    if (failures == 0) std::puts("circuit_cell: ok");
    return failures == 0 ? 0 : 1;
}
