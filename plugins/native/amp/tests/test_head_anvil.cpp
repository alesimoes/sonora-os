// SPDX-License-Identifier: GPL-3.0-or-later
//
// Anvil's parts list against its own solution of the netlist: a nodal
// analysis written here, sharing only the published valve law with the engine.
// It holds the voltages the drawing prints, the tone stack's closed form, the
// cell solver's answer, and that every control and switch does its job.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include "../src/heads/heads.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/tone_stack.h"

namespace {

using namespace sonora;
using namespace sonora::native::amp;
using dsp::CircuitSpec;
using dsp::Node;
using dsp::Part;
using dsp::PartKind;
using Complex = std::complex<double>;

int failures = 0;
void check(bool ok, const char* what, double measured = 0.0, double wanted = 0.0) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s: measured %g, wanted %g\n", what, measured, wanted);
}
double db(Complex x) { return 20.0 * std::log10(std::abs(x) + 1e-30); }

using Positions = std::array<double, kHeadKnobCount>;
// Log pots stand at an end, where every taper agrees.
Positions positions() {
    Positions p;
    p.fill(0.5);
    for (auto k : {HeadKnob::Gain, HeadKnob::Bass, HeadKnob::Master, HeadKnob::Gain2, HeadKnob::Bass2,
                   HeadKnob::Master2})
        p[at(k)] = 1.0;
    return p;
}

double wiper_share(const Part& part, const Positions& pos) {
    const double x = pos[part.control];
    return part.taper == dsp::PotTaper::Log ? dsp::tone_stack_log_taper(x) : x;
}

struct Branch {
    Node a, b;
    double siemens, farads;
};
std::vector<Branch> branches(const CircuitSpec& c, const Positions& pos) {
    std::vector<Branch> out;
    const auto ohms = [&](Node a, Node b, double r) {
        if (a != b) out.push_back({a, b, 1.0 / std::max(r, 1.0), 0.0});
    };
    for (const Part& p : c.part) {
        if (p.kind == PartKind::End) break;
        if (p.kind == PartKind::Resistor) ohms(p.a, p.b, p.value.v);
        if (p.kind == PartKind::Capacitor) out.push_back({p.a, p.b, 0.0, p.value.v});
        if (p.kind == PartKind::Pot) {
            const double share = wiper_share(p, pos);
            ohms(p.a, p.w, p.value.v * (1.0 - share));
            ohms(p.w, p.b, p.value.v * share);
        }
    }
    for (std::uint32_t t = 0; t < c.triodes; ++t)
        out.push_back({c.triode[t].grid, c.triode[t].plate, 0.0, c.triode[t].device.c_gp});
    return out;
}

template <class T>
using Matrix = std::array<std::array<T, dsp::kMaxNodes>, dsp::kMaxNodes>;

// Rows of held or unused nodes become identity; rhs holds their values.
template <class T>
std::array<T, dsp::kMaxNodes> solve(Matrix<T> m, std::array<T, dsp::kMaxNodes> rhs,
                                    const std::array<bool, dsp::kMaxNodes>& held) {
    constexpr std::uint32_t n = dsp::kMaxNodes;
    for (std::uint32_t i = 0; i < n; ++i)
        if (held[i]) {
            m[i].fill(T{});
            m[i][i] = T(1.0);
        }
    for (std::uint32_t col = 0; col < n; ++col) {
        std::uint32_t best = col;
        for (std::uint32_t r = col + 1; r < n; ++r)
            if (std::abs(m[r][col]) > std::abs(m[best][col])) best = r;
        std::swap(m[col], m[best]);
        std::swap(rhs[col], rhs[best]);
        for (std::uint32_t r = col + 1; r < n; ++r) {
            const T f = m[r][col] / m[col][col];
            for (std::uint32_t k = col; k < n; ++k) m[r][k] -= f * m[col][k];
            rhs[r] -= f * rhs[col];
        }
    }
    std::array<T, n> x{};
    for (std::uint32_t i = n; i-- > 0;) {
        T sum = rhs[i];
        for (std::uint32_t k = i + 1; k < n; ++k) sum -= m[i][k] * x[k];
        x[i] = sum / m[i][i];
    }
    return x;
}

template <class T>
void stamp(Matrix<T>& m, Node a, Node b, T y) {
    m[a][a] += y;
    m[b][b] += y;
    m[a][b] -= y;
    m[b][a] -= y;
}

struct Netlist {
    const CircuitSpec& c;
    Positions pos;
    std::array<bool, dsp::kMaxNodes> held{};
    std::array<double, dsp::kMaxNodes> rest{};

    Netlist(const CircuitSpec& spec, const Positions& p) : c(spec), pos(p) {
        std::array<bool, dsp::kMaxNodes> used{};
        for (const Branch& b : branches(c, pos)) used[b.a] = used[b.b] = true;
        for (std::uint32_t i = 0; i < dsp::kMaxNodes; ++i) held[i] = !used[i];
        held[dsp::kGround] = held[dsp::kInput] = held[dsp::kFeedback] = true;
        for (const Part& part : c.part) {
            if (part.kind == PartKind::End) break;
            if (part.kind != PartKind::Supply) continue;
            held[part.a] = true;
            rest[part.a] = part.value.v;
        }
        operating_point();
    }

    // The valves' currents out of each node at v, and their slopes.
    void valves(const std::array<double, dsp::kMaxNodes>& v, Matrix<double>& j,
                std::array<double, dsp::kMaxNodes>& f) const {
        for (std::uint32_t t = 0; t < c.triodes; ++t) {
            const dsp::TriodeAt& at_ = c.triode[t];
            const Node g = at_.grid, p = at_.plate, k = at_.cathode;
            const dsp::TriodeCurrents i =
                dsp::triode_currents(dsp::TriodeLaw::Dempwolf, at_.device, v[g] - v[k], v[p] - v[k]);
            f[p] += i.ip;
            f[g] += i.ig;
            f[k] -= i.ip + i.ig;
            const auto slope = [&](Node row, double dg, double dp) {
                j[row][g] += dg;
                j[row][p] += dp;
                j[row][k] -= dg + dp;
            };
            slope(p, i.dip_dvgk, i.dip_dvpk);
            slope(g, i.dig_dvgk, 0.0);
            slope(k, -(i.dip_dvgk + i.dig_dvgk), -i.dip_dvpk);
        }
    }

    // Damped Newton with the capacitors open.
    void operating_point() {
        std::array<double, dsp::kMaxNodes> v = rest;
        for (std::uint32_t t = 0; t < c.triodes; ++t) {
            if (!held[c.triode[t].plate]) v[c.triode[t].plate] = 250.0;
            v[c.triode[t].cathode] = 2.0;
        }
        double step = 0.0;
        for (int it = 0; it < 2000; ++it) {
            Matrix<double> j{};
            std::array<double, dsp::kMaxNodes> f{};
            for (const Branch& b : branches(c, pos)) stamp(j, b.a, b.b, b.siemens);
            for (std::uint32_t r = 0; r < dsp::kMaxNodes; ++r) {
                for (std::uint32_t k = 0; k < dsp::kMaxNodes; ++k) f[r] += j[r][k] * v[k];
                j[r][r] += 1e-12;
            }
            valves(v, j, f);
            for (std::uint32_t r = 0; r < dsp::kMaxNodes; ++r) f[r] = held[r] ? 0.0 : -f[r];
            const auto d = solve(j, f, held);
            step = 0.0;
            for (std::uint32_t r = 0; r < dsp::kMaxNodes; ++r) {
                v[r] += std::max(-5.0, std::min(5.0, d[r]));
                step = std::max(step, std::abs(d[r]));
            }
            if (step < 1e-7) break;
        }
        check(step < 1e-5, "the netlist's operating point converges", step, 0.0);
        rest = v;
    }

    // Every node's voltage for 1 V at `source`, linearised at rest.
    std::array<Complex, dsp::kMaxNodes> at_hz(double hz, Node source = dsp::kInput) const {
        Matrix<Complex> m{};
        const Complex s(0.0, 2.0 * 3.14159265358979323846 * hz);
        for (const Branch& b : branches(c, pos)) stamp(m, b.a, b.b, b.siemens + s * b.farads);
        Matrix<double> j{};
        std::array<double, dsp::kMaxNodes> f{};
        valves(rest, j, f);
        for (std::uint32_t r = 0; r < dsp::kMaxNodes; ++r) {
            m[r][r] += 1e-12;
            for (std::uint32_t k = 0; k < dsp::kMaxNodes; ++k) m[r][k] += j[r][k];
        }
        std::array<Complex, dsp::kMaxNodes> rhs{};
        rhs[source] = 1.0;
        return solve(m, rhs, held);
    }
    double gain_db(double hz) const { return db(at_hz(hz)[c.output[0]]); }
};

HeadSwitches switches(std::uint32_t channel) {
    HeadSwitches s;
    s.channel = channel;
    return s;
}
std::uint8_t knob(HeadKnob first, std::uint32_t ch) { return at(channel_knob(first, ch)); }

bool reads(const HeadSpec& h, std::uint8_t control) {
    const auto in = [&](const CircuitSpec& c) {
        return std::any_of(c.part, c.part + dsp::kMaxParts, [&](const Part& p) {
            return p.kind == PartKind::Pot && p.control == control;
        });
    };
    return in(h.inverter) || std::any_of(h.cell, h.cell + h.cells, in);
}

void each_channel_reads_its_own_six_knobs() {
    for (std::uint32_t ch = 0; ch < 2; ++ch) {
        const HeadSpec h = anvil(switches(ch));
        check(h.cells == 4, "cells", h.cells, 4);
        for (auto k : {HeadKnob::Gain, HeadKnob::Bass, HeadKnob::Middle, HeadKnob::Treble, HeadKnob::Presence,
                       HeadKnob::Master}) {
            check(reads(h, knob(k, ch)), "a knob of the channel is a part", knob(k, ch), 1);
            check(!reads(h, knob(k, 1 - ch)), "a knob of the other channel is not", knob(k, 1 - ch), 0);
        }
    }
}

// Section 4's printed voltages. The cold stage's two do not agree with its own
// resistors (0.22 mA by the plate, 0.15 mA by the cathode), so it is wider.
void printed_voltages() {
    struct Printed {
        std::uint32_t cell, triode;
        double plate, cathode, cathode_tolerance;
    };
    const Printed printed[] = {{0, 0, 200, 1.6, 0.2}, {1, 0, 280, 2.0, 0.2}, {2, 0, 384, 6.0, 0.4},
                               {3, 0, 213, 1.6, 0.2}, {3, 1, 415, 216, 0.15}};
    for (std::uint32_t ch = 0; ch < 2; ++ch) {
        const HeadSpec h = anvil(switches(ch));
        for (const Printed& p : printed) {
            const Netlist n(h.cell[p.cell], positions());
            const dsp::TriodeAt& t = h.cell[p.cell].triode[p.triode];
            // The follower's plate is its supply node: the drawing's 415 V is after a drop not modelled.
            check(std::abs(n.rest[t.plate] / p.plate - 1.0) < 0.15, "plate volts", n.rest[t.plate], p.plate);
            check(std::abs(n.rest[t.cathode] / p.cathode - 1.0) < p.cathode_tolerance, "cathode volts",
                  n.rest[t.cathode], p.cathode);
        }
    }
}

// The stack alone (master and presence taken out) against Yeh and Smith's closed form.
void tone_stack_matches_closed_form() {
    for (std::uint32_t ch = 0; ch < 2; ++ch) {
        CircuitSpec c = anvil(switches(ch)).cell[3];
        const std::uint8_t treble = knob(HeadKnob::Treble, ch);
        Node out = 0;
        std::uint32_t end = 0;
        while (end < dsp::kMaxParts && c.part[end].kind != PartKind::End) {
            if (c.part[end].kind == PartKind::Pot && c.part[end].control == treble) out = c.part[end].w;
            ++end;
        }
        // Master is last; the second channel's presence is the three before it.
        for (std::uint32_t i = end - (ch == 0 ? 1 : 4); i < end; ++i) c.part[i] = Part{};
        const dsp::ToneStackCircuit yeh{250e3, 1e6, 25e3, 47e3, ch == 0 ? 600e-12 : 680e-12, 20e-9, 20e-9};
        for (double setting : {0.2, 0.8}) {
            Positions pos = positions();
            pos[treble] = setting;
            pos[knob(HeadKnob::Middle, ch)] = 1.0 - setting;
            pos[knob(HeadKnob::Bass, ch)] = setting;
            const Netlist n(c, pos);
            for (double hz : {60.0, 500.0, 2000.0, 8000.0}) {
                const auto v = n.at_hz(hz);
                const double got = db(v[out] / v[c.triode[1].cathode]);
                const double want = db(dsp::tone_stack_response(
                    yeh, setting, dsp::tone_stack_log_taper(setting), 1.0 - setting, hz));
                check(std::abs(got - want) < 0.1, "tone stack dB", got, want);
            }
        }
    }
}

void cell_solver_agrees_with_the_netlist() {
    for (std::uint32_t ch = 0; ch < 2; ++ch) {
        const HeadSpec h = anvil(switches(ch));
        const Positions pos = positions();
        std::vector<const CircuitSpec*> all;
        for (std::uint32_t i = 0; i < h.cells; ++i) all.push_back(&h.cell[i]);
        all.push_back(&h.inverter);
        double input_v = 0.0;
        for (const CircuitSpec* c : all) {
            const Netlist n(*c, pos);
            dsp::CircuitCell cell;
            const char* error = "";
            const bool ok = cell.prepare(*c, 192000.0, input_v, pos.data(), kHeadKnobCount, &error);
            check(ok, error);
            if (!ok) continue;
            for (std::uint32_t o = 0; o < c->outputs; ++o) {
                const Node node = c->output[o];
                check(std::abs(cell.rest_voltage(node) - n.rest[node]) < 0.5, "rest volts",
                      cell.rest_voltage(node), n.rest[node]);
                for (double hz : {80.0, 1000.0, 6000.0}) {
                    const double got = db(cell.small_signal(hz, o)), want = db(n.at_hz(hz)[node]);
                    check(std::abs(got - want) < 0.5, c->name, got, want);
                }
            }
            input_v = n.rest[c->output[0]];
        }
    }
}

// How much `control` raises a cell's gain at `hz` from 0 to 10.
double lift(const CircuitSpec& c, std::uint8_t control, double hz) {
    Positions low = positions(), high = positions();
    low[control] = 0.1;
    high[control] = 1.0;
    return Netlist(c, high).gain_db(hz) - Netlist(c, low).gain_db(hz);
}

void every_knob_does_its_job() {
    for (std::uint32_t ch = 0; ch < 2; ++ch) {
        const HeadSpec h = anvil(switches(ch));
        const double gain = lift(h.cell[1], knob(HeadKnob::Gain, ch), 200.0);
        const double bass = lift(h.cell[3], knob(HeadKnob::Bass, ch), 80.0);
        const double middle = lift(h.cell[3], knob(HeadKnob::Middle, ch), 600.0);
        const double treble = lift(h.cell[3], knob(HeadKnob::Treble, ch), 6000.0);
        const double master = lift(h.cell[3], knob(HeadKnob::Master, ch), 1000.0);
        check(gain > 10.0, "gain lifts", gain, 10);
        check(bass > 6.0, "bass lifts", bass, 6);
        check(middle > 4.0, "middle lifts", middle, 4);
        check(treble > 3.0, "treble lifts", treble, 3);
        check(master > 20.0, "master lifts", master, 20);
    }
    // Channel 2: a shunt after the stack. Channel 1: it takes treble out of
    // what comes back round the loop, so the closed amplifier has more.
    const double shunt = lift(anvil(switches(1)).cell[3], knob(HeadKnob::Presence, 1), 6000.0);
    check(shunt > 1.5, "channel 2 presence lifts", shunt, 1.5);
    const HeadSpec h = [] {
        HeadSwitches s = switches(0);
        s.modern = false;
        return anvil(s);
    }();
    const auto returned = [&](double position) {
        Positions pos = positions();
        pos[knob(HeadKnob::Presence, 0)] = position;
        const auto v = Netlist(h.inverter, pos).at_hz(6000.0, dsp::kFeedback);
        return db(v[h.inverter.output[0]] - v[h.inverter.output[1]]);
    };
    check(returned(0.0) - returned(1.0) > 3.0, "channel 1 presence cuts the loop's treble",
          returned(0.0) - returned(1.0), 3);
}

void every_switch_changes_parts() {
    HeadSwitches s;
    const HeadSpec modern = anvil(s);
    s.modern = false;
    const HeadSpec vintage = anvil(s);
    const auto fed = [](const CircuitSpec& c) {
        return std::count_if(c.part, c.part + dsp::kMaxParts, [](const Part& p) {
            return p.kind != PartKind::End && (p.a == dsp::kFeedback || p.b == dsp::kFeedback);
        });
    };
    check(fed(modern.inverter) == 0, "modern opens the loop", fed(modern.inverter), 0);
    check(fed(vintage.inverter) == 1, "vintage closes it", fed(vintage.inverter), 1);

    s.tube_rectifier = true;
    const HeadSpec tube = anvil(s);
    check(tube.power.rail.source_ohms.v > 2.0 * vintage.power.rail.source_ohms.v, "the tube rectifier gives way",
          tube.power.rail.source_ohms.v, vintage.power.rail.source_ohms.v);
    check(tube.power.rail.idle_v.v < vintage.power.rail.idle_v.v, "and sits lower", tube.power.rail.idle_v.v,
          vintage.power.rail.idle_v.v);

    s.pentodes = true;
    const HeadSpec pentodes = anvil(s);
    check(pentodes.power.device.mu != tube.power.device.mu, "the other valves", pentodes.power.device.mu,
          tube.power.device.mu);
    check(pentodes.power.bias_v.v == -39.0 && tube.power.bias_v.v == -51.0, "and their bias",
          pentodes.power.bias_v.v, -39);
}

// Guesses added later show here.
void guesses_are_counted() {
    const HeadSpec h = anvil(HeadSwitches{});
    std::uint32_t guesses = 0;
    const auto count = [&](const CircuitSpec& c) {
        for (const Part& p : c.part)
            guesses += p.kind != PartKind::End && p.value.origin == dsp::Origin::Assumed;
    };
    for (std::uint32_t i = 0; i < h.cells; ++i) count(h.cell[i]);
    count(h.inverter);
    // The input stopper, one coupling capacitor (in two cells), and the
    // inverter's input, second grid and supply.
    check(guesses == 6, "assumed parts in the preamp", guesses, 6);
}

}  // namespace

int main() {
    each_channel_reads_its_own_six_knobs();
    printed_voltages();
    tone_stack_matches_closed_form();
    cell_solver_agrees_with_the_netlist();
    every_knob_does_its_job();
    every_switch_changes_parts();
    guesses_are_counted();
    std::printf("anvil: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
