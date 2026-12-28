// SPDX-License-Identifier: GPL-3.0-or-later
//
// Forge: two channels with a boost each, a notch switch, and Focus in the
// feedback path. Note section 6 (the two-channel head, not the later
// three-channel one, which has no published drawing) and its tone stack table.
// Sourced: stages, stacks, power stage, feedback. Doubtful: boost and follower
// parts, which position of the notch is which. Assumed: routing, supply volts,
// transformer.
//
// Channel 0 ("1") is the lead, the plain knobs; channel 1 ("2") the clean or
// rhythm one, the _2 knobs: it takes the stack from the first stage's plate.
// The routing between the stages was not traced on the drawing, so this is our
// arrangement of its stages:
//   lead:   V1 - gain - V2 - [V3B with boost] - V3A + follower - stack - master - V4B
//   rhythm: V1 - stack - gain - V2 - master - V4B
// Stages with nothing but a resistor between them share a cell, so no source
// impedance is lost at a cut.
#include "heads.h"

namespace sonora::native::amp {
namespace {

using namespace dsp;

void add(CircuitSpec& c, const Part& part) {
    for (Part& slot : c.part)
        if (slot.kind == PartKind::End) {
            slot = part;
            return;
        }
}

void valve(CircuitSpec& c, Node grid, Node plate, Node cathode, const TriodeDevice& device = {}) {
    c.triode[c.triodes++] = {grid, plate, cathode, device};
}

// V1's two halves wired in parallel: one valve of twice the current.
TriodeDevice paralleled() {
    TriodeDevice d;
    d.g *= 2.0;
    d.gg *= 2.0;
    d.ig0 *= 2.0;
    d.k_kg1 *= 0.5;
    d.k_rgi *= 0.5;
    d.c_gp *= 2.0;
    return d;
}

// V1 from the guitar, plate at node 4. Grid stopper and leak are not on the
// note; the 560 written by hand beside the cathode resistor is not used.
void input_stage(CircuitSpec& c) {
    constexpr Node g = 3, p = 4, k = 5, b = 6;
    add(c, resistor(kInput, g, assumed(68e3)));
    add(c, resistor(g, kGround, assumed(1e6)));
    add(c, supply(b, assumed(300)));
    add(c, resistor(b, p, sourced(47e3)));
    add(c, resistor(k, kGround, doubtful(1.37e3)));
    add(c, capacitor(k, kGround, sourced(47e-6)));
    valve(c, g, p, k, paralleled());
}

struct StackNodes {
    Node top, out, x, m, n, wiper;
};

// The passive three-knob stack in ToneStackCircuit's order, its slope resistor
// apart (the notch switch changes it).
void tone_stack(CircuitSpec& c, Node from, const StackNodes& s, std::uint32_t channel, Value slope,
                double mid_ohms) {
    add(c, capacitor(from, s.top, sourced(270e-12)));
    add(c, pot(s.top, s.out, s.m, sourced(250e3), at(channel_knob(HeadKnob::Treble, channel)), PotTaper::Linear));
    add(c, resistor(from, s.x, slope));
    add(c, capacitor(s.x, s.m, sourced(100e-9)));
    add(c, capacitor(s.x, s.wiper, sourced(47e-9)));
    add(c, pot(s.m, s.m, s.n, sourced(250e3), at(channel_knob(HeadKnob::Bass, channel)), PotTaper::Log));
    add(c, pot(s.n, s.wiper, kGround, sourced(mid_ohms), at(channel_knob(HeadKnob::Middle, channel)),
               PotTaper::Linear));
}

// The channel's master, into the 330k and 22k before the recovery stage. The
// master's own value is not on the note.
void master_and_pad(CircuitSpec& c, Node from, Node wiper, Node pad, std::uint32_t channel) {
    add(c, pot(from, wiper, kGround, assumed(1e6), at(channel_knob(HeadKnob::Master, channel)), PotTaper::Log));
    add(c, resistor(wiper, pad, sourced(330e3)));
    add(c, resistor(pad, kGround, sourced(22e3)));
}

// V4B, common to both channels, loaded by the inverter's input capacitor.
CircuitSpec recovery() {
    constexpr Node p = 3, k = 4, b = 5, out = 6;
    CircuitSpec c;
    c.name = "recovery stage";
    add(c, supply(b, assumed(330)));
    add(c, resistor(b, p, sourced(100e3)));
    add(c, resistor(k, kGround, sourced(1.5e3)));
    add(c, capacitor(k, kGround, sourced(22e-6)));
    add(c, capacitor(p, out, sourced(10e-9)));
    add(c, resistor(out, kGround, sourced(470e3)));
    c.load_parts = 2;
    valve(c, kInput, p, k);
    c.output[0] = p;
    return c;
}

// The grid network of the two V3 stages, from a plate: coupling, series and
// shunt. The note gives the values (100k, 221k, 2.2M), not where each sits.
void interstage(CircuitSpec& c, Node from, Node mid, Node grid, Value coupling, Value shunt) {
    add(c, capacitor(from, mid, coupling));
    add(c, resistor(mid, grid, doubtful(221e3)));
    add(c, resistor(grid, kGround, shunt));
}

CircuitSpec lead_front(bool boost) {
    constexpr Node p = 4, a = 7, w = 8, p2 = 9, k2 = 10, b2 = 11, mid = 12, next = 13;
    CircuitSpec c;
    c.name = "input and second stage";
    input_stage(c);
    add(c, capacitor(p, a, sourced(1e-9)));
    add(c, pot(a, w, kGround, sourced(1e6), at(HeadKnob::Gain), PotTaper::Log));
    add(c, supply(b2, assumed(330)));
    add(c, resistor(b2, p2, sourced(100e3)));
    add(c, resistor(k2, kGround, sourced(1.5e3)));
    add(c, capacitor(k2, kGround, doubtful(22e-6)));  // which half is which channel's
    valve(c, w, p2, k2);
    interstage(c, p2, mid, next, sourced(47e-9), doubtful(boost ? 2.2e6 : 100e3));
    c.load_parts = 3;
    c.output[0] = p2;
    return c;
}

CircuitSpec boost_stage() {
    constexpr Node a = 3, g = 4, p = 5, k = 6, b = 7, mid = 8, next = 9;
    CircuitSpec c;
    c.name = "boost stage";
    interstage(c, kInput, a, g, sourced(47e-9), doubtful(2.2e6));
    add(c, supply(b, assumed(330)));
    add(c, resistor(b, p, sourced(100e3)));
    add(c, resistor(k, kGround, sourced(1.5e3)));
    add(c, capacitor(k, kGround, sourced(22e-6)));
    valve(c, g, p, k);
    interstage(c, p, mid, next, sourced(22e-9), doubtful(100e3));
    c.load_parts = 3;
    c.output[0] = p;
    return c;
}

CircuitSpec lead_back(bool boost) {
    constexpr Node a = 3, g = 4, p = 5, k = 6, b = 7, f = 8, mw = 15, pad = 16;
    constexpr StackNodes stack{9, 10, 11, 12, 13, 14};
    CircuitSpec c;
    c.name = "third stage, follower and lead stack";
    interstage(c, kInput, a, g, sourced(boost ? 22e-9 : 47e-9), doubtful(100e3));
    add(c, supply(b, assumed(330)));
    add(c, resistor(b, p, sourced(100e3)));
    add(c, resistor(k, kGround, sourced(1.5e3)));
    add(c, capacitor(k, kGround, sourced(22e-6)));
    add(c, capacitor(p, kGround, doubtful(1e-9)));
    add(c, resistor(f, kGround, doubtful(100e3)));
    valve(c, g, p, k);
    valve(c, p, b, f);  // the follower, direct coupled
    tone_stack(c, f, stack, 0, sourced(33e3), 50e3);
    master_and_pad(c, stack.out, mw, pad, 0);
    c.output[0] = pad;
    return c;
}

CircuitSpec rhythm(bool notch) {
    constexpr Node p = 4, b = 6, vw = 13, bright = 14, p2 = 15, k2 = 16, a = 17, mw = 18, pad = 19;
    constexpr StackNodes stack{7, 8, 9, 10, 11, 12};
    CircuitSpec c;
    c.name = "input stage, rhythm stack and second stage";
    input_stage(c);
    // The notch switch shorts the 68k in series with the 33k, or not. Which
    // position does which was not determined: here "on" leaves both in.
    tone_stack(c, p, stack, 1, doubtful(notch ? 33e3 + 68e3 : 33e3), 25e3);
    add(c, pot(stack.out, vw, kGround, sourced(1e6), at(HeadKnob::Gain2), PotTaper::Log));
    add(c, capacitor(stack.out, bright, assumed(500e-12)));
    add(c, pot(bright, vw, vw, assumed(10e6), at(HeadKnob::Bright), PotTaper::Linear));
    add(c, resistor(b, p2, sourced(100e3)));
    add(c, resistor(k2, kGround, sourced(1.5e3)));
    add(c, capacitor(k2, kGround, doubtful(1e-6)));
    valve(c, vw, p2, k2);
    add(c, capacitor(p2, a, sourced(4.7e-9)));
    master_and_pad(c, a, mw, pad, 1);
    c.output[0] = pad;
    return c;
}

// V5. Output 0 is the driven side's plate, as power_stage.cpp (SIGN) has it: the
// load is then in phase with the input, and fed to the foot of the tail it
// opposes it. Focus is the rheostat in the feedback
// path (up: more feedback), presence shunts the foot of the tail.
CircuitSpec inverter() {
    constexpr Node g1 = 3, g2 = 4, join = 5, k = 6, foot = 7, b = 8, pa = 9, pb = 10, pres = 11, f1 = 12, f2 = 13,
                   load_a = 14, load_b = 15;
    CircuitSpec c;
    c.name = "phase inverter";
    add(c, capacitor(kInput, g1, sourced(10e-9)));
    add(c, capacitor(g2, foot, sourced(100e-9)));  // the other grid hears the feedback
    add(c, resistor(g1, join, sourced(470e3)));
    add(c, resistor(g2, join, sourced(470e3)));
    add(c, resistor(k, join, sourced(680)));
    add(c, resistor(join, foot, sourced(6.8e3)));
    add(c, resistor(foot, kGround, sourced(6.8e3)));
    add(c, supply(b, assumed(380)));
    add(c, resistor(b, pa, sourced(82.5e3)));
    add(c, resistor(b, pb, sourced(100e3)));
    add(c, capacitor(foot, pres, sourced(100e-9)));
    add(c, pot(pres, kGround, kGround, sourced(25e3), at(HeadKnob::Presence), PotTaper::Linear));
    add(c, capacitor(kFeedback, f1, sourced(22e-6)));
    add(c, resistor(f1, f2, sourced(33e3)));
    add(c, pot(f2, foot, foot, sourced(250e3), at(HeadKnob::Depth), PotTaper::Linear));
    // The copy of the power grids' networks.
    add(c, capacitor(pb, load_a, sourced(22e-9)));
    add(c, resistor(load_a, kGround, sourced(150e3)));
    add(c, capacitor(pa, load_b, sourced(22e-9)));
    add(c, resistor(load_b, kGround, sourced(150e3)));
    c.load_parts = 4;
    valve(c, g1, pa, k);
    valve(c, g2, pb, k);
    c.outputs = 2;
    c.output[0] = pa;
    c.output[1] = pb;
    return c;
}

// Four 6L6GC, fixed bias. The valve law is a nominal Koren fit of that type
// (not fitted by us), and iron and rail are our choice.
PowerStageSpec power_stage() {
    PowerStageSpec p;
    const dsp::PowerTube tube = dsp::tube_6l6gc();
    p.device = tube.device;
    p.device_origin = tube.origin;
    p.tubes_per_side = 2;
    p.coupling_f = sourced(22e-9);
    p.grid_leak_ohms = sourced(150e3);
    p.grid_stop_ohms = sourced(2.7e3);
    p.screen_ohms = sourced(1e3);
    p.grid_current_ohms = assumed(1e3);
    p.bias_v = sourced(-47);
    p.cathode_ohms = assumed(0);
    p.cathode_f = assumed(0);
    p.transformer.plate_to_plate_ohms = assumed(2.0e3);
    p.transformer.primary_h = assumed(20);
    p.transformer.leakage_h = assumed(8e-3);
    p.transformer.winding_ohms = assumed(80);
    p.transformer.winding_f = assumed(1e-9);
    p.load.nominal_ohms = assumed(16);
    p.rail = {assumed(470), assumed(465), assumed(120), assumed(220e-6)};
    p.feedback_tap = assumed(0.5);
    return p;
}

}  // namespace

HeadSpec forge(const HeadSwitches& s) {
    HeadSpec h;
    if (s.channel == 0) {
        h.cell[h.cells++] = lead_front(s.boost);
        if (s.boost) h.cell[h.cells++] = boost_stage();
        h.cell[h.cells++] = lead_back(s.boost);
    } else {
        h.cell[h.cells++] = rhythm(s.notch);
    }
    h.cell[h.cells++] = recovery();
    h.inverter = inverter();
    h.power = power_stage();
    return h;
}

}  // namespace sonora::native::amp
