// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Crown head against a second reading of its drawing (note section 3):
// the netlist in heads/crown_reference.h, typed again by node name and solved
// there with its own copy of the triode law. CircuitCell playing
// crown_head()'s parts list must agree with it: operating point, small signal
// of every stage with every control moved, the tone stack against the analytic
// response, the feedback path, and the sign of the loop through the power
// stage. What the two share: the log taper's law and the pot's two resistors.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <string>
#include <vector>

#include "heads/crown_reference.h"
#include "heads/loaded_spec.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/power_stage.h"
#include "sonora/dsp/tone_stack.h"

namespace {

using namespace sonora;
using namespace native::suites::amp_heads::crown_reference;

constexpr double kPi = 3.14159265358979323846;
constexpr double kRate = 192000.0;
constexpr std::uint32_t kCrownRow = 2;  // of kHeads
constexpr double kFreqs[] = {20, 100, 500, 1000, 5000, 10000};

int failures = 0;
void check(bool ok, const std::string& what, double got) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s: %g\n", what.c_str(), got);
}

// --- the model against it --------------------------------------------------

struct Stage {
    const char* name;
    Net (*net)();
    std::vector<const char*> out;
};
const std::vector<Stage>& stages() {
    static const std::vector<Stage> s = {{"input", input_net, {"p1"}},
                                         {"cold", cold_net, {"p2"}},
                                         {"follower", follower_net, {"f"}},
                                         {"inverter", inverter_net, {"pa", "pb"}}};
    return s;
}

const dsp::CircuitSpec& spec_of(const native::amp::HeadSpec& h, std::size_t stage) {
    return stage < h.cells ? h.cell[stage] : h.inverter;
}

struct Chain {
    std::vector<dsp::CircuitCell> cell{4};
    std::vector<Solver> ref;
    bool ok = true;
    Chain(const native::amp::HeadSpec& h, const Knobs& k) {
        double rest = 0.0;
        for (std::size_t i = 0; i < stages().size(); ++i) {
            ref.emplace_back(stages()[i].net(), k, rest);
            check(ref[i].converged(), std::string(stages()[i].name) + ": the reference did not converge", 0);
            const char* error = "";
            const bool made = cell[i].prepare(spec_of(h, i), kRate, rest, k.data(),
                                              native::amp::kHeadKnobCount, &error);
            check(made, std::string(stages()[i].name) + " does not solve: " + error, 0);
            ok = ok && made;
            rest = ref[i].dc(stages()[i].out[0]);
        }
    }
};

Knobs noon() {
    Knobs k;
    k.fill(0.5);
    return k;
}
double db(Phasor v) { return 20 * std::log10(std::max(std::abs(v), 1e-12)); }

void operating_points(const native::amp::HeadSpec& h) {
    Chain c(h, noon());
    if (!c.ok) return;
    for (std::size_t i = 0; i < stages().size(); ++i) {
        const dsp::CircuitSpec& spec = spec_of(h, i);
        std::uint32_t valve = 0;
        for (const El& e : stages()[i].net()) {
            if (e.kind != 'T') continue;
            if (valve >= spec.triodes) break;
            const dsp::TriodeAt& at = spec.triode[valve++];
            const std::pair<dsp::Node, std::string> nodes[] = {{at.grid, e.a}, {at.plate, e.b}, {at.cathode, e.w}};
            for (const auto& [node, name] : nodes) {
                const double want = c.ref[i].dc(name), got = c.cell[i].rest_voltage(node);
                check(std::fabs(got - want) <= std::max(0.01 * std::fabs(want), 0.01),
                      std::string(stages()[i].name) + " rest volts at " + name, got - want);
            }
        }
        check(valve == spec.triodes, std::string(stages()[i].name) + " has another number of valves", valve);
    }
    // What the drawing prints, within ADR-0417's 15 %. The second stage's
    // plate is left out: see crown_head.cpp.
    const struct {
        std::size_t stage;
        const char* node;
        double volts;
    } printed[] = {{0, "p1", 250}, {0, "k1", 2}, {1, "k2", 3}, {2, "f", 170}};
    for (const auto& p : printed)
        check(std::fabs(c.ref[p.stage].dc(p.node) / p.volts - 1.0) <= 0.15,
              std::string("printed volts at ") + p.node, c.ref[p.stage].dc(p.node));
}

void compare(const native::amp::HeadSpec& h, const Knobs& k, const std::string& at) {
    Chain c(h, k);
    if (!c.ok) return;
    for (std::size_t i = 0; i < stages().size(); ++i)
        for (std::uint32_t o = 0; o < stages()[i].out.size(); ++o)
            for (const double f : kFreqs) {
                const double diff = db(c.cell[i].small_signal(f, o)) - db(c.ref[i].ac(f, stages()[i].out[o]));
                check(std::fabs(diff) <= 0.2,
                      std::string(stages()[i].name) + " " + at + " at " + std::to_string(f) + " Hz, dB", diff);
            }
}

// Every control of the panel: the model follows the netlist at three positions
// and the control does something. Presence is in the loop: feedback_path().
void controls(const native::amp::HeadSpec& h) {
    const std::pair<HeadKnob, const char*> panel[] = {{HeadKnob::Gain, "gain"},     {HeadKnob::Master, "master"},
                                                      {HeadKnob::Bass, "bass"},     {HeadKnob::Middle, "middle"},
                                                      {HeadKnob::Treble, "treble"}, {HeadKnob::Presence, "presence"}};
    for (const auto& [knob, name] : panel) {
        const auto i = static_cast<std::size_t>(knob);
        for (const double pos : {0.05, 0.5, 1.0}) {
            Knobs k = noon();
            k[i] = pos;
            compare(h, k, std::string(name) + " " + std::to_string(pos));
        }
        if (knob == HeadKnob::Presence) continue;
        Knobs low = noon(), high = noon();
        low[i] = 0.05;
        high[i] = 1.0;
        Chain a(h, low), b(h, high);
        if (!a.ok || !b.ok) continue;
        double most = 0.0;
        for (std::size_t s = 0; s < stages().size(); ++s)
            for (const double f : kFreqs)
                most = std::max(most, std::fabs(db(a.cell[s].small_signal(f, 0)) - db(b.cell[s].small_signal(f, 0))));
        check(most > 3.0, std::string(name) + " moves nothing, dB", most);
    }
    // And no other knob of the engine reaches this head.
    Knobs other = noon();
    for (std::uint32_t i = 0; i < native::amp::kHeadKnobCount; ++i) {
        bool mine = false;
        for (const auto& p : panel) mine = mine || static_cast<std::uint32_t>(p.first) == i;
        if (!mine) other[i] = 1.0;
    }
    Chain a(h, noon()), b(h, other);
    if (!a.ok || !b.ok) return;
    for (std::size_t s = 0; s < stages().size(); ++s)
        for (const double f : kFreqs)
            check(a.cell[s].small_signal(f, 0) == b.cell[s].small_signal(f, 0),
                  "a knob not on the panel changes " + std::string(stages()[s].name), f);
}

// The stack alone, ideal source and no load: the netlist above against Yeh
// and Smith's transfer function, which shares nothing with either solver.
void tone_stack() {
    const dsp::ToneStackCircuit drawing{250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9};
    for (const double t : {0.05, 0.5, 1.0})
        for (const double l : {0.05, 0.5, 1.0})
            for (const double m : {0.05, 0.5, 1.0}) {
                Knobs k = noon();
                k[static_cast<std::size_t>(HeadKnob::Treble)] = t;
                k[static_cast<std::size_t>(HeadKnob::Bass)] = l;
                k[static_cast<std::size_t>(HeadKnob::Middle)] = m;
                const Solver s(stack_net("in"), k, 0.0);
                for (const double f : kFreqs) {
                    const double diff = db(s.ac(f, "tw")) - db(dsp::tone_stack_response(
                                                               drawing, t, dsp::tone_stack_log_taper(l), m, f));
                    check(std::fabs(diff) <= 0.1, "tone stack at " + std::to_string(f) + " Hz, dB", diff);
                }
            }
}

// The single bin at `hz` of 0.1 s after 0.3 s of settling, over the source's.
template <class Tick>
Phasor measure(double hz, double amplitude, Tick tick) {
    const int settle = static_cast<int>(0.3 * kRate), n = static_cast<int>(0.1 * kRate);
    Phasor sum;
    for (int i = 0; i < settle + n; ++i) {
        const double w = 2 * kPi * hz * i / kRate;
        const double y = tick(amplitude * std::sin(w));
        if (i >= settle) sum += y * std::exp(Phasor(0.0, -w));
    }
    return sum * Phasor(0.0, 2.0 / n) / amplitude;
}

// Feedback tap to the driven plate, sample by sample: what presence shapes.
void feedback_path(const native::amp::HeadSpec& h) {
    double treble[2] = {};
    int which = 0;
    for (const double presence : {0.05, 1.0}) {
        Knobs k = noon();
        k[static_cast<std::size_t>(HeadKnob::Presence)] = presence;
        Chain c(h, k);
        if (!c.ok) return;
        const double rest = c.ref[2].dc("f"), rest_out = c.ref[3].dc("pa");
        for (const double f : {100.0, 1000.0, 5000.0}) {
            c.cell[3].reset();
            const Phasor got = measure(f, 0.05, [&](double fb) {
                double out[dsp::kMaxOutputs] = {};
                c.cell[3].solve(rest, fb, out);
                c.cell[3].commit();
                return out[0] - rest_out;
            });
            const double diff = db(got) - db(c.ref[3].ac(f, "pa", "fb"));
            check(std::fabs(diff) <= 0.3, "feedback path at " + std::to_string(f) + " Hz, dB", diff);
            if (f == 5000.0) treble[which++] = db(got);
        }
    }
    check(treble[0] - treble[1] > 6.0, "presence takes too little treble out of the loop, dB",
          treble[0] - treble[1]);
}

// The power stage rests where a fixed-bias pair does, and its tap fed back
// opposes the input: a loop of the wrong sign would oscillate.
void power() {
    const char* why = "";
    const native::amp::HeadSpec h = native::suites::amp_heads::matched_head(kCrownRow, {}, &why);
    if (h.cells == 0) {
        check(false, std::string("power stage: ") + why, 0);
        return;
    }
    Chain c(h, noon());
    if (!c.ok) return;
    const double rest = c.ref[2].dc("f");
    dsp::PowerStage stage;
    const char* error = "";
    if (!stage.prepare(h.power, kRate, c.ref[3].dc("pa"), c.ref[3].dc("pb"), &error)) {
        check(false, std::string("power stage: ") + error, 0);
        return;
    }
    const double idle = stage.rest_current_per_tube();
    check(idle > 0.015 && idle < 0.055, "idle current of one power valve, A", idle);
    c.cell[3].reset();
    const Phasor loop = measure(400.0, 0.05, [&](double fb) {
        double out[dsp::kMaxOutputs] = {};
        c.cell[3].solve(rest, fb, out);
        c.cell[3].commit();
        const double load = stage.solve(out[0], out[1]);
        stage.commit();
        return load;
    });
    const double gain = (h.power.feedback_tap.v * loop).real();
    check(gain < 0.0, "the feedback loop's sign", gain);
}

// Only the preamp and inverter supplies and the capacitor between the plates
// are guesses among the parts of the cells.
void origins(const native::amp::HeadSpec& h) {
    int assumed = 0;
    for (std::size_t i = 0; i < stages().size(); ++i)
        for (const dsp::Part& p : spec_of(h, i).part) {
            if (p.kind == dsp::PartKind::End) break;
            assumed += p.value.origin == dsp::Origin::Assumed;
        }
    check(assumed == 4, "assumed parts in the cells", assumed);
}

}  // namespace

int main() {
    const native::amp::HeadSpec h = native::amp::crown_head({});
    check(h.cells == 3, "cells", h.cells);
    if (h.cells != 3) return 1;
    origins(h);
    tone_stack();
    operating_points(h);
    controls(h);
    feedback_path(h);
    power();
    std::printf("crown head: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
