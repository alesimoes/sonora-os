// SPDX-License-Identifier: GPL-3.0-or-later
//
// Razor: two channels, high gain, four beam tetrodes. Values: section 1 of
// brain/research/2026-12-27-classic-heads-circuit-values.md.
//
// Sourced: every preamp stage and its coupling, the shared tone stack, the
// inverter with its coupling, the power stage's grid parts and the feedback
// loop with presence and resonance.
// Assumed: supply voltages, bias, output transformer, the rhythm
// channel's bright capacitor.
// Doubtful: the 33n of the presence pair, and how the note's lists of parts
// are wired (the pre pots, the 1M after the two late stages).
//
// Our choice for the routing nobody traced: "crunch" (rhythm only) takes the
// relay's 220k off the third grid and puts the 22u across the second
// cathode; the lead channel has both that way.
//
// What the contract cannot say yet: the 100p from each power grid to ground
// and the 400 ohm the four screens share. An amendment to ask.
#include "heads.h"

namespace sonora::native::amp {
namespace {

using namespace dsp;

struct Builder {
    CircuitSpec c;
    std::uint32_t n = 0;
    bool in_load = false;
    explicit Builder(const char* name) { c.name = name; }
    void add(const Part& p) {
        c.part[n++] = p;
        c.load_parts += in_load;
    }
    // What is added from here on is the copy of the next network (load_parts).
    void load() { in_load = true; }
    CircuitSpec valve(Node grid, Node plate, Node cathode, Node out) {
        c.triodes = 1;
        c.triode[0] = {grid, plate, cathode, {}};
        c.outputs = 1;
        c.output[0] = out;
        return c;
    }
};

constexpr double kPreampV = 390.0;
constexpr double kInverterV = 420.0;

struct Channel {
    bool lead;
    bool hot;  // lead, or rhythm with crunch in
};

// Plate load, supply and cathode resistor of a common-cathode stage.
void triode_dc(Builder& s, Node b, Node p, Node k, double r_plate, double r_cathode) {
    s.add(supply(b, assumed(kPreampV)));
    s.add(resistor(b, p, sourced(r_plate)));
    s.add(resistor(k, kGround, sourced(r_cathode)));
}

// From the first plate through the channel's series pair into its pre pot.
// `t` is the pot's top, `w` its wiper, `spare` a node for the bright switch.
void pre_pot(Builder& s, const Channel& ch, Node from, Node x, Node t, Node w, Node spare) {
    const auto knob = at(ch.lead ? HeadKnob::Gain2 : HeadKnob::Gain);
    s.add(capacitor(from, x, sourced(22e-9)));
    s.add(resistor(x, t, sourced(470e3)));
    s.add(capacitor(x, t, sourced(ch.lead ? 2.2e-9 : 270e-12)));
    s.add(pot(t, w, kGround, sourced(1e6), knob, PotTaper::Log));
    if (ch.lead) {
        s.add(capacitor(t, w, doubtful(1e-9)));
    } else {
        // The bright switch: 10M in series with the capacitor when out.
        s.add(capacitor(t, spare, assumed(1e-9)));
        s.add(pot(spare, w, w, assumed(10e6), at(HeadKnob::Bright), PotTaper::Linear));
    }
}

CircuitSpec input_stage(const Channel& ch) {
    constexpr Node a = 3, b = 4, g = 5, p = 6, k = 7, sup = 8, x = 9, t = 10, w = 11, br = 12;
    Builder s("input stage");
    s.add(resistor(kInput, a, sourced(22e3)));
    s.add(capacitor(a, b, doubtful(100e-9)));
    s.add(resistor(b, kGround, sourced(1e6)));
    s.add(resistor(b, g, sourced(68e3)));
    s.add(capacitor(g, kGround, sourced(39e-12)));
    triode_dc(s, sup, p, k, 220e3, 1.82e3);
    s.add(capacitor(k, kGround, sourced(1e-6)));
    s.load();
    pre_pot(s, ch, p, x, t, w, br);
    return s.valve(g, p, k, p);
}

// The network from the second plate to the third grid.
void to_third_grid(Builder& s, const Channel& ch, Node from, Node m, Node g) {
    s.add(capacitor(from, m, sourced(22e-9)));
    s.add(resistor(m, g, sourced(470e3)));
    s.add(resistor(g, kGround, sourced(1e6)));
    if (!ch.hot) s.add(resistor(g, kGround, sourced(220e3)));
}

CircuitSpec gain_stage(const Channel& ch) {
    // br and sw last: a position that does not use them leaves no gap.
    constexpr Node x = 3, t = 4, w = 5, g = 6, p = 7, k = 8, sup = 9, m = 10, g2 = 11, br = 12, sw = 13;
    Builder s("second stage");
    pre_pot(s, ch, kInput, x, t, w, br);
    s.add(resistor(w, g, sourced(470e3)));
    triode_dc(s, sup, p, k, 100e3, 1.82e3);
    s.add(capacitor(k, kGround, sourced(1e-6)));
    if (ch.hot) {
        s.add(capacitor(k, kGround, sourced(22e-6)));
    } else {
        s.add(capacitor(k, sw, sourced(22e-6)));
        s.add(resistor(sw, kGround, sourced(47e3)));
    }
    s.load();
    to_third_grid(s, ch, p, m, g2);
    return s.valve(g, p, k, p);
}

CircuitSpec cold_clipper(const Channel& ch) {
    constexpr Node m = 3, g = 4, p = 5, k = 6, sup = 7, n = 8;
    Builder s("cold clipper");
    to_third_grid(s, ch, kInput, m, g);
    triode_dc(s, sup, p, k, 100e3, 39e3);
    s.load();
    s.add(capacitor(p, n, sourced(22e-9)));
    s.add(resistor(n, kGround, sourced(330e3)));
    s.add(capacitor(n, kGround, sourced(1e-9)));
    return s.valve(g, p, k, p);
}

CircuitSpec fourth_stage() {
    constexpr Node n = 3, g = 4, p = 5, k = 6, sup = 7, q = 8, g2 = 9;
    Builder s("fourth stage");
    s.add(capacitor(kInput, n, sourced(22e-9)));
    s.add(resistor(n, kGround, sourced(330e3)));
    s.add(capacitor(n, kGround, sourced(1e-9)));
    s.add(resistor(n, g, sourced(220e3)));
    triode_dc(s, sup, p, k, 220e3, 1.82e3);
    s.add(capacitor(k, kGround, sourced(1e-6)));
    s.load();
    s.add(capacitor(p, q, sourced(22e-9)));
    s.add(resistor(q, g2, doubtful(1e6)));
    s.add(resistor(g2, kGround, doubtful(100e3)));
    return s.valve(g, p, k, p);
}

CircuitSpec fifth_stage() {
    constexpr Node q = 3, g = 4, p = 5, k = 6, sup = 7, r = 8, g2 = 9;
    Builder s("fifth stage");
    s.add(capacitor(kInput, q, sourced(22e-9)));
    s.add(resistor(q, g, doubtful(1e6)));
    s.add(resistor(g, kGround, doubtful(100e3)));
    triode_dc(s, sup, p, k, 220e3, 2.2e3);
    s.load();
    s.add(capacitor(p, r, sourced(22e-9)));
    s.add(resistor(r, g2, doubtful(1e6)));
    s.add(resistor(g2, kGround, sourced(1e6)));
    return s.valve(g, p, k, p);
}

// The stack's input: 33k to ground and 10n + 47k to ground.
void stack_shunt(Builder& s, Node in, Node u) {
    s.add(resistor(in, kGround, sourced(33e3)));
    s.add(capacitor(in, u, sourced(10e-9)));
    s.add(resistor(u, kGround, sourced(47e3)));
}

// Feedback from its own plate to its own grid, behind the coupling capacitor;
// the output is the far side of that capacitor, where the 470k starts.
CircuitSpec sixth_stage() {
    constexpr Node r = 3, g = 4, p = 5, k = 6, sup = 7, o = 8, in = 9, u = 10;
    Builder s("sixth stage");
    s.add(capacitor(kInput, r, sourced(22e-9)));
    s.add(resistor(r, g, doubtful(1e6)));
    s.add(resistor(g, kGround, sourced(1e6)));
    triode_dc(s, sup, p, k, 100e3, 2.2e3);
    s.add(capacitor(p, o, sourced(22e-9)));
    s.add(resistor(o, g, sourced(1e6)));
    s.load();
    s.add(resistor(o, in, sourced(470e3)));
    stack_shunt(s, in, u);
    return s.valve(g, p, k, o);
}

// The shared stack, the channel's post pot and the stage that drives the
// inverter.
CircuitSpec stack_and_driver(const Channel& ch) {
    constexpr Node in = 3, u = 4, a = 5, slope = 6, c = 7, e = 8, mw = 9, out = 10, g = 11, p = 12, k = 13,
                   sup = 14, z = 15;
    Builder s("tone stack and driver");
    s.add(resistor(kInput, in, sourced(470e3)));
    stack_shunt(s, in, u);
    s.add(capacitor(in, a, sourced(570e-12)));  // 470p and 100p
    s.add(resistor(in, slope, sourced(47e3)));
    s.add(capacitor(slope, c, sourced(22e-9)));
    s.add(capacitor(slope, mw, sourced(22e-9)));
    s.add(pot(a, out, c, sourced(250e3), at(HeadKnob::Treble), PotTaper::Linear));
    s.add(pot(c, c, e, sourced(1e6), at(HeadKnob::Bass), PotTaper::Log));
    s.add(pot(e, mw, kGround, sourced(50e3), at(HeadKnob::Middle), PotTaper::Linear));
    s.add(pot(out, g, kGround, sourced(1e6), at(ch.lead ? HeadKnob::Master2 : HeadKnob::Master), PotTaper::Log));
    s.add(supply(sup, assumed(kPreampV)));
    s.add(resistor(sup, p, sourced(68e3)));
    s.add(resistor(k, kGround, sourced(3.3e3)));
    s.add(capacitor(k, kGround, sourced(4.7e-9)));
    s.load();
    s.add(capacitor(p, z, assumed(22e-9)));
    s.add(resistor(z, kGround, sourced(1e6)));
    return s.valve(g, p, k, p);
}

// Long-tailed pair. The feedback returns to the bottom of the 10k; resonance
// is in series with its 39k, presence shunts that node to ground.
CircuitSpec inverter() {
    constexpr Node x = 3, ga = 4, gb = 5, pa = 6, pb = 7, k = 8, j = 9, m = 10, sup = 11, f = 12, q = 13, xa = 14,
                   xb = 15, fb = 16;
    Builder s("inverter");
    s.add(capacitor(kInput, x, sourced(22e-9)));
    s.add(resistor(x, ga, sourced(100e3)));
    s.add(resistor(x, j, sourced(1e6)));
    s.add(resistor(gb, j, sourced(1e6)));
    s.add(capacitor(gb, m, sourced(47e-9)));
    s.add(supply(sup, assumed(kInverterV)));
    s.add(resistor(sup, pa, sourced(82e3)));
    s.add(resistor(sup, pb, sourced(100e3)));
    s.add(resistor(k, j, sourced(470)));
    s.add(resistor(j, m, sourced(10e3)));
    s.add(resistor(m, kGround, sourced(4.7e3)));
    // The feedback node is behind 22u: no direct current from the tail leaves
    // through the loop's resistors.
    s.add(capacitor(m, fb, sourced(22e-6)));
    s.add(resistor(kFeedback, f, sourced(39e3)));
    // Resonance: 0 shorts the 6.8n.
    s.add(pot(f, f, fb, sourced(1e6), at(HeadKnob::Depth), PotTaper::Log));
    s.add(capacitor(f, fb, sourced(6.8e-9)));
    // Presence: 100n and 33n to a variable resistor to ground, shorted at 10.
    // No part of the 10k is across the tail.
    s.add(capacitor(fb, q, sourced(100e-9)));
    s.add(capacitor(fb, q, doubtful(33e-9)));
    s.add(pot(kGround, q, q, sourced(10e3), at(HeadKnob::Presence), PotTaper::Log));
    // The power grids' coupling and leaks.
    s.load();
    s.add(capacitor(pa, xa, sourced(47e-9)));
    s.add(resistor(xa, kGround, sourced(220e3)));
    s.add(capacitor(pb, xb, sourced(47e-9)));
    s.add(resistor(xb, kGround, sourced(220e3)));
    s.c.triodes = 2;
    s.c.triode[0] = {ga, pa, k, {}};
    s.c.triode[1] = {gb, pb, k, {}};
    s.c.outputs = 2;
    s.c.output[0] = pa;
    s.c.output[1] = pb;
    return s.c;
}

PowerStageSpec power_stage() {
    PowerStageSpec p;
    const dsp::PowerTube tube = dsp::tube_6l6gc();
    p.device = tube.device;
    p.device_origin = tube.origin;
    p.tubes_per_side = 2;
    p.coupling_f = sourced(47e-9);
    p.grid_leak_ohms = sourced(220e3);
    p.grid_stop_ohms = sourced(2.2e3);
    p.screen_ohms = sourced(100);
    p.grid_current_ohms = assumed(1e3);
    p.bias_v = assumed(-52);
    p.cathode_ohms = assumed(0);
    p.cathode_f = assumed(0);
    OutputTransformerSpec& t = p.transformer;
    t.plate_to_plate_ohms = assumed(2000);
    t.primary_h = assumed(20);
    t.leakage_h = assumed(10e-3);
    t.winding_ohms = assumed(80);
    t.winding_f = assumed(1e-9);
    // A large core: with primary_h, 10 mH without the iron and so saturation at
    // 6 Vs, which full power reaches at about 18 Hz.
    t.core = {0.01, 600.0, 0.03125, 0.02, 0.3, 2e-5};
    p.load.nominal_ohms = assumed(16);
    p.rail = {assumed(475), assumed(470), assumed(150), assumed(100e-6)};
    // The drawing's lead is the secondary's top; which impedance that is: ours.
    p.feedback_tap = assumed(1.0);
    return p;
}

}  // namespace

HeadSpec razor(const HeadSwitches& s) {
    const bool lead = s.channel >= 1;
    const Channel ch{lead, lead || s.crunch};
    HeadSpec h;
    h.cells = 7;
    h.cell[0] = input_stage(ch);
    h.cell[1] = gain_stage(ch);
    h.cell[2] = cold_clipper(ch);
    h.cell[3] = fourth_stage();
    h.cell[4] = fifth_stage();
    h.cell[5] = sixth_stage();
    h.cell[6] = stack_and_driver(ch);
    h.inverter = inverter();
    h.power = power_stage();
    return h;
}

}  // namespace sonora::native::amp
