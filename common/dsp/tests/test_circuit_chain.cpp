// SPDX-License-Identifier: GPL-3.0-or-later
//
// CircuitChain against the same two stages written as one cell, which cuts
// nothing: the plate between them carries the second valve's Miller
// capacitance and its grid current in both, and a copy of the parts has
// neither. Then the chain's own contract: rest, silence, pots, copies.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "sonora/dsp/circuit_chain.h"
#include "sonora/dsp/math.h"

namespace {

using namespace sonora::dsp;

constexpr double kRate = 192000.0;
constexpr double kNoon[] = {0.5};

struct Sheet {
    CircuitSpec c;
    std::uint32_t n = 0;
    void add(const Part& p) { c.part[n++] = p; }
    void load(const Part& p) {
        add(p);
        ++c.load_parts;
    }
    void valve(Node g, Node p, Node k) { c.triode[c.triodes++] = {g, p, k, {}}; }
};

void first(Sheet& s, Node g, Node b, Node p, Node k) {
    s.add(resistor(kInput, g, assumed(68e3)));
    s.add(resistor(g, kGround, assumed(1e6)));
    s.add(supply(b, assumed(300)));
    s.add(resistor(b, p, assumed(220e3)));
    s.add(resistor(k, kGround, assumed(1.8e3)));
    s.add(capacitor(k, kGround, assumed(1e-6)));
    s.valve(g, p, k);
}

// The second stage's network from `from`: straight on its grid, or behind a
// capacitor, a pot and a grid stopper.
void between(Sheet& s, bool direct, Node from, Node x, Node g) {
    if (direct) {
        s.add(resistor(from, g, assumed(1e6)));
        s.add(resistor(g, kGround, assumed(10e3)));
        return;
    }
    s.add(capacitor(from, x, assumed(22e-9)));
    s.add(pot(x, g, kGround, assumed(1e6), 0, PotTaper::Linear));
}

void second(Sheet& s, Node g, Node b, Node p, Node k) {
    s.add(supply(b, assumed(300)));
    s.add(resistor(b, p, assumed(100e3)));
    s.add(resistor(k, kGround, assumed(1.8e3)));
    s.valve(g, p, k);
}

struct Pair {
    CircuitSpec cut[2], whole;
};
Pair pair(bool direct) {
    Sheet a, b, w;
    first(a, 3, 4, 5, 6);
    a.load(capacitor(5, 7, assumed(22e-9)));
    a.load(resistor(7, kGround, assumed(1e6)));
    a.c.output[0] = 5;
    between(b, direct, kInput, 3, 4);
    second(b, 4, 5, 6, 7);
    b.c.output[0] = 6;
    first(w, 3, 4, 5, 6);
    between(w, direct, 5, 7, 8);
    second(w, 8, 9, 10, 11);
    w.c.output[0] = 10;
    return {{a.c, b.c}, w.c};
}

bool prepare(CircuitChain& chain, const Pair& p, const double* controls = kNoon) {
    const char* error = "";
    const bool ok = chain.prepare(p.cut, 1, p.cut[1], kRate, controls, 1, &error);
    if (!ok) std::printf("chain: %s\n", error);
    return ok;
}

double step(CircuitChain& chain, double x) {
    double out[kMaxOutputs] = {};
    const double driven = chain.play(x, 0.0);
    chain.last().solve(driven, 0.0, out);
    chain.last().commit();
    return out[0];
}

double step(CircuitCell& cell, double x) {
    double out[kMaxOutputs] = {};
    cell.solve(x, 0.0, out);
    cell.commit();
    return out[0];
}

// The worst difference over the output's swing, once settled.
int same_as_uncut(bool direct, double volts, double hz, double bar) {
    const Pair p = pair(direct);
    CircuitChain chain;
    CircuitCell whole;
    const char* error = "";
    CHECK(prepare(chain, p));
    CHECK(whole.prepare(p.whole, kRate, 0.0, kNoon, 1, &error));
    CHECK_LE(std::fabs(chain.last().rest_voltage(6) - whole.rest_voltage(10)), 1e-5, "rest of the second plate, V");
    CHECK_LE(std::fabs(chain.cell(0).rest_voltage(5) - whole.rest_voltage(5)), 1e-5, "rest of the first plate, V");
    double lo = 1e9, hi = -1e9, sum = 0.0;
    std::uint32_t count = 0;
    for (int n = 0; n < 38400; ++n) {
        const double x = volts * std::sin(kTwoPi * hz * n / kRate);
        const double a = step(chain, x), b = step(whole, x);
        if (n < 19200) continue;
        lo = std::min(lo, b);
        hi = std::max(hi, b);
        sum += (a - b) * (a - b);
        ++count;
    }
    CHECK(hi > lo);
    std::printf("direct %d, %g V at %g Hz: ", direct, volts, hz);
    CHECK_LE(std::sqrt(sum / count) / (hi - lo), bar, "rms difference over the swing");
    CHECK(chain.restarts() == 0);
    return 0;
}

int silence_is_rest() {
    for (bool direct : {false, true}) {
        CircuitChain chain;
        CHECK(prepare(chain, pair(direct)));
        const double rest = chain.last().rest_voltage(6);
        for (int n = 0; n < 1000; ++n) CHECK(step(chain, 0.0) == rest);
        CHECK(chain.at_rest());
        step(chain, 0.1);
        CHECK(!chain.at_rest());
        for (int n = 0; n < 500; ++n) step(chain, 5.0 * std::sin(0.03 * n));
        chain.reset();
        CHECK(chain.at_rest() && step(chain, 0.0) == rest);
    }
    return 0;
}

// The first sample after a rest moves by what went in, not by a rest the cells
// did not agree on.
int leaves_rest_quietly() {
    for (bool direct : {false, true}) {
        CircuitChain chain;
        CHECK(prepare(chain, pair(direct)));
        const double rest = chain.last().rest_voltage(6);
        double worst = 0.0;
        for (int n = 0; n < 2000; ++n) worst = std::max(worst, std::fabs(step(chain, 1e-12) - rest));
        CHECK_LE(worst, 1e-6, "drift from rest, V");
    }
    return 0;
}

// A pot turned at rest gives the chain that was prepared with it there.
int pots_at_rest_settle() {
    const Pair p = pair(false);
    constexpr double kHigh[] = {0.9};
    CircuitChain moved, there;
    CHECK(prepare(moved, p) && prepare(there, p, kHigh));
    moved.set_controls(kHigh);
    CHECK(moved.at_rest());
    double worst = 0.0;
    for (int n = 0; n < 9600; ++n) {
        const double x = 0.05 * std::sin(kTwoPi * 440.0 * n / kRate);
        worst = std::max(worst, std::fabs(step(moved, x) - step(there, x)));
    }
    CHECK_LE(worst, 1e-4, "turned against prepared, V");
    return 0;
}

int a_copy_plays_on() {
    const Pair p = pair(false);
    CircuitChain a, b;
    CHECK(prepare(a, p) && prepare(b, p));
    for (int n = 0; n < 5000; ++n) step(a, 2.0 * std::sin(0.02 * n));
    b.copy_state(a);
    for (int n = 5000; n < 10000; ++n) CHECK(step(a, 2.0 * std::sin(0.02 * n)) == step(b, 2.0 * std::sin(0.02 * n)));
    return 0;
}

// Nothing of what played before a reset() is heard after it, to the bit. At
// more than one level: only a note that ended near rest leaves slopes of the
// valves that still pass for good ones there, and those outlived a reset.
int reset_forgets() {
    for (double volts : {0.003, 0.01, 0.03, 0.1, 1.0}) {
        CircuitChain chain;
        CHECK(prepare(chain, pair(false)));
        std::vector<double> fresh(3000);
        const auto note = [volts](std::size_t n) { return volts * std::cos(0.02 * static_cast<double>(n)); };
        for (std::size_t n = 0; n < fresh.size(); ++n) fresh[n] = step(chain, note(n));
        chain.reset();
        for (std::size_t n = 0; n < fresh.size(); ++n) CHECK(step(chain, note(n)) == fresh[n]);
    }
    return 0;
}

int stays_finite() {
    CircuitChain chain;
    CHECK(prepare(chain, pair(false)));
    std::uint32_t noise = 1;
    for (int n = 0; n < 50000; ++n) {
        noise = noise * 1664525u + 1013904223u;
        const double x = n % 5000 == 17 ? NAN : n % 5000 == 18 ? INFINITY : 100.0 * (noise / 2147483648.0 - 1.0);
        CHECK(std::isfinite(step(chain, x)));
    }
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += same_as_uncut(false, 1e-3, 10000.0, 1e-4);
    failures += same_as_uncut(false, 0.1, 1000.0, 1e-4);
    // The second grid conducts and the first valve cuts off.
    failures += same_as_uncut(false, 4.0, 1000.0, 2e-3);
    failures += same_as_uncut(true, 0.1, 1000.0, 1e-4);
    failures += silence_is_rest();
    failures += leaves_rest_quietly();
    failures += pots_at_rest_settle();
    failures += a_copy_plays_on();
    failures += reset_forgets();
    failures += stays_finite();
    std::printf("circuit chain: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
