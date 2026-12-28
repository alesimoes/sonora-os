// SPDX-License-Identifier: GPL-3.0-or-later
//
// Anvil: two whole channels, a choice of rectifier and of power tubes.
// brain/research/2026-12-27-classic-heads-circuit-values.md, section 4 (the
// early two-channel circuit).
// Sourced: preamp with its voltages, power stage, bias, supply, feedback and
// the switch that opens it. Doubtful: one stack capacitor, one inverter plate,
// the series input capacitor pair, the feedback tap, and which channel keeps
// the 680k // 2n. Assumed: transformer, valve fits, and every value the
// section does not print.
//
// Channel 1 (switches.channel 0) keeps the 680k // 2n before the gain pot,
// has the smaller treble capacitor and its presence in the feedback loop.
// Channel 2 shorts that pair, and its presence is a shunt from the treble
// wiper. The section says the pair is "switched out" and names no channel.
// The 47k in series with the cathode capacitors is taken as shorted on both.
//
//   V1A -> gain -> V2A -> V2B (cold) -> V3A = V3B -> stack -> master -> inverter
#include "heads.h"

namespace sonora::native::amp {

namespace {

using namespace dsp;

struct Parts {
    CircuitSpec& spec;
    std::uint32_t count = 0;
    bool in_load = false;
    void add(const Part& p) noexcept {
        spec.part[count++] = p;
        spec.load_parts += in_load;
    }
    // What is added from here on is the copy of the next network (load_parts).
    void load() noexcept { in_load = true; }
};

// From V1A's plate to V2A's grid. V1A's load and V2A's input are the same parts.
void gain_network(Parts& n, std::uint32_t ch, Node from, Node a, Node x, Node top, Node wiper, Node grid) {
    n.add(capacitor(from, a, sourced(20e-9)));
    Node series = a;
    if (ch == 0) {
        n.add(resistor(a, x, doubtful(680e3)));
        n.add(capacitor(a, x, doubtful(2e-9)));
        series = x;
    }
    n.add(resistor(series, top, sourced(2.2e6)));
    n.add(capacitor(series, top, sourced(82e-12)));
    n.add(resistor(top, kGround, sourced(2.2e6)));
    const std::uint8_t gain = at(channel_knob(HeadKnob::Gain, ch));
    n.add(pot(top, wiper, kGround, sourced(1e6), gain, PotTaper::Log));
    n.add(capacitor(top, wiper, sourced(1e-9)));  // bright
    n.add(resistor(wiper, grid, sourced(470e3)));
    n.add(capacitor(grid, kGround, sourced(20e-12)));
}

void cold_grid_network(Parts& n, Node from, Node a, Node grid) {
    n.add(capacitor(from, a, assumed(20e-9)));
    n.add(resistor(a, grid, sourced(470e3)));
    n.add(resistor(grid, kGround, sourced(1e6)));
}

void third_grid_network(Parts& n, Node from, Node a, Node grid) {
    n.add(capacitor(from, a, sourced(20e-9)));
    n.add(resistor(a, grid, sourced(220e3)));
    n.add(resistor(grid, kGround, sourced(330e3)));
}

CircuitSpec input_stage(std::uint32_t ch) {
    constexpr Node g = 3, p = 4, k = 5, b = 6, a = 7, x = 8, top = 9, wiper = 10, next = 11;
    CircuitSpec c;
    c.name = "input stage";
    Parts n{c};
    n.add(resistor(kInput, g, assumed(68e3)));
    n.add(resistor(g, kGround, sourced(1e6)));
    n.add(supply(b, sourced(402)));
    n.add(resistor(b, p, sourced(220e3)));
    n.add(resistor(k, kGround, sourced(1.8e3)));
    n.add(capacitor(k, kGround, sourced(1e-6)));
    n.load();
    gain_network(n, ch, p, a, x, top, wiper, next);
    c.triodes = 1;
    c.triode[0] = {g, p, k, {}};
    c.output[0] = p;
    return c;
}

CircuitSpec second_stage(std::uint32_t ch) {
    constexpr Node a = 3, x = 4, top = 5, wiper = 6, g = 7, p = 8, k = 9, b = 10, ya = 11, yg = 12;
    CircuitSpec c;
    c.name = "second stage";
    Parts n{c};
    gain_network(n, ch, kInput, a, x, top, wiper, g);
    n.add(supply(b, sourced(406)));
    n.add(resistor(b, p, sourced(100e3)));
    n.add(resistor(k, kGround, sourced(1.8e3)));
    n.add(capacitor(k, kGround, sourced(1e-6)));
    n.load();
    cold_grid_network(n, p, ya, yg);
    c.triodes = 1;
    c.triode[0] = {g, p, k, {}};
    c.output[0] = p;
    return c;
}

CircuitSpec cold_stage() {
    constexpr Node ya = 3, g = 4, p = 5, k = 6, b = 7, za = 8, zg = 9;
    CircuitSpec c;
    c.name = "cold stage";
    Parts n{c};
    cold_grid_network(n, kInput, ya, g);
    n.add(supply(b, sourced(406)));
    n.add(resistor(b, p, sourced(100e3)));
    n.add(capacitor(b, p, sourced(1e-9)));
    n.add(resistor(k, kGround, sourced(39e3)));
    n.load();
    third_grid_network(n, p, za, zg);
    c.triodes = 1;
    c.triode[0] = {g, p, k, {}};
    c.output[0] = p;
    return c;
}

// The third gain stage, its follower, the channel's tone stack and master.
CircuitSpec stack_stage(std::uint32_t ch) {
    constexpr Node za = 3, g = 4, b = 5, p = 6, k = 7, follower = 8, tt = 9, slope = 10, tb = 11, mt = 12, mw = 13,
                   out = 14, master = 15, pa = 16, pb = 17;
    CircuitSpec c;
    c.name = "stack stage";
    Parts n{c};
    third_grid_network(n, kInput, za, g);
    n.add(supply(b, sourced(422)));
    n.add(resistor(b, p, sourced(220e3)));
    n.add(resistor(k, kGround, sourced(1.8e3)));
    n.add(capacitor(k, kGround, sourced(1e-6)));
    n.add(resistor(follower, kGround, sourced(100e3)));

    // Treble pot from tt to tb, bass in series below it, middle to ground.
    n.add(capacitor(follower, tt, ch == 0 ? doubtful(600e-12) : sourced(680e-12)));
    n.add(resistor(follower, slope, sourced(47e3)));
    n.add(capacitor(slope, tb, sourced(20e-9)));
    n.add(capacitor(slope, mw, sourced(20e-9)));
    n.add(pot(tt, out, tb, sourced(250e3), at(channel_knob(HeadKnob::Treble, ch)), PotTaper::Linear));
    n.add(pot(tb, tb, mt, sourced(1e6), at(channel_knob(HeadKnob::Bass, ch)), PotTaper::Log));
    n.add(pot(mt, mw, kGround, sourced(25e3), at(channel_knob(HeadKnob::Middle, ch)), PotTaper::Linear));

    if (ch != 0) {
        // Turned up, the shunt's resistance grows and less treble is lost.
        n.add(capacitor(out, pa, sourced(3e-9)));
        n.add(resistor(pa, pb, sourced(22e3)));
        n.add(pot(pb, pb, kGround, sourced(25e3), at(channel_knob(HeadKnob::Presence, ch)), PotTaper::Linear));
    }
    n.add(pot(out, master, kGround, sourced(1e6), at(channel_knob(HeadKnob::Master, ch)), PotTaper::Log));

    c.triodes = 2;
    c.triode[0] = {g, p, k, {}};
    c.triode[1] = {p, b, follower, {}};
    c.output[0] = master;
    return c;
}

CircuitSpec phase_inverter(std::uint32_t ch, bool modern) {
    constexpr Node g1 = 3, g2 = 4, j = 5, k = 6, f = 7, b = 8, p1 = 9, p2 = 10, fx = 11, pr = 12, o1 = 13, o2 = 14;
    CircuitSpec c;
    c.name = "phase inverter";
    Parts n{c};
    n.add(capacitor(kInput, g1, assumed(22e-9)));
    n.add(resistor(g1, j, sourced(1e6)));
    n.add(resistor(g2, j, sourced(1e6)));
    n.add(resistor(k, j, sourced(470)));
    n.add(resistor(j, f, sourced(10e3)));
    n.add(resistor(f, kGround, sourced(4.7e3)));
    n.add(capacitor(g2, f, assumed(100e-9)));
    n.add(supply(b, assumed(422)));
    n.add(resistor(b, p1, sourced(82e3)));
    n.add(resistor(b, p2, doubtful(90e3)));
    n.add(capacitor(p1, b, sourced(120e-12)));
    n.add(capacitor(p2, b, sourced(120e-12)));
    n.add(capacitor(p1, p2, sourced(75e-12)));
    if (!modern) {
        n.add(capacitor(kFeedback, fx, sourced(100e-9)));
        n.add(resistor(fx, f, sourced(47e3)));
    }
    if (ch == 0) {
        // Turned up, the capacitor shunts the feedback node's treble.
        n.add(capacitor(f, pr, sourced(100e-9)));
        n.add(pot(pr, kGround, kGround, sourced(25e3), at(channel_knob(HeadKnob::Presence, ch)),
                  PotTaper::Linear));
    }
    // The power stage's grid network, as the plates' load.
    n.load();
    n.add(capacitor(p1, o1, sourced(47e-9)));
    n.add(resistor(o1, kGround, sourced(220e3)));
    n.add(capacitor(p2, o2, sourced(47e-9)));
    n.add(resistor(o2, kGround, sourced(220e3)));
    c.triodes = 2;
    c.triode[0] = {g1, p1, k, {}};
    c.triode[1] = {g2, p2, k, {}};
    c.outputs = 2;
    c.output[0] = p1;  // the driven side: the loop is negative through it
    c.output[1] = p2;
    return c;
}

PowerStageSpec output_stage(const HeadSwitches& s) {
    PowerStageSpec w;
    // Koren's nominal fits for the two types; no row of the note holds them.
    w.device = s.pentodes ? PentodeDevice{11.0, 1.35, 650.0, 4200.0, 60.0, 24.0}
                          : PentodeDevice{8.7, 1.35, 1460.0, 4500.0, 48.0, 12.0};
    w.device_origin = Origin::Assumed;
    w.tubes_per_side = 2;
    w.coupling_f = sourced(47e-9);
    w.grid_leak_ohms = sourced(220e3);
    w.grid_stop_ohms = sourced(1.5e3);
    w.screen_ohms = sourced(1e3);
    w.grid_current_ohms = assumed(1.5e3);
    w.bias_v = s.pentodes ? sourced(-39) : sourced(-51);
    w.cathode_ohms = sourced(0);
    w.cathode_f = sourced(0);

    w.transformer.plate_to_plate_ohms = assumed(2000);
    w.transformer.primary_h = assumed(12);
    w.transformer.leakage_h = assumed(8e-3);
    w.transformer.winding_ohms = assumed(60);

    w.load.nominal_ohms = assumed(16);

    // Tube rectifier: two 5U4 drop more and give way further than silicon.
    // The reservoir is the drawing's 220u pair, taken as in series.
    w.rail.idle_v = s.tube_rectifier ? assumed(430) : sourced(460);
    w.rail.screen_idle_v = s.tube_rectifier ? assumed(424) : sourced(454);
    w.rail.source_ohms = s.tube_rectifier ? assumed(180) : assumed(60);
    w.rail.reservoir_f = doubtful(110e-6);
    w.feedback_tap = doubtful(0.707);  // the 8 ohm tap of a 16 ohm load
    return w;
}

}  // namespace

HeadSpec anvil(const HeadSwitches& s) {
    const std::uint32_t ch = s.channel == 0 ? 0 : 1;
    HeadSpec h;
    h.cells = 4;
    h.cell[0] = input_stage(ch);
    h.cell[1] = second_stage(ch);
    h.cell[2] = cold_stage();
    h.cell[3] = stack_stage(ch);
    h.inverter = phase_inverter(ch, s.modern);
    h.power = output_stage(s);
    return h;
}

}  // namespace sonora::native::amp
