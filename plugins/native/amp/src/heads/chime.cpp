// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chime: small pentodes on a cathode resistor, no feedback, treble and bass
// only, and Cut across the inverter's plates. Note section 5 and its table of
// tone stacks; values not on a row there are assumed().
//
// Cells: the input pair on its shared cathode; the gain stage, its direct
// follower and the stack; the Master (no valve); then the inverter. The
// original has no Master, so it has a cell of its own, driven by an ideal
// source: at 10 the output is the input and the stack sees no extra part.
//
// The other channel is not played, but its triode is in the first cell with a
// quiet grid: it carries half the current of the shared cathode resistor, and
// so sets the played half's bias.
//
// Not matched: the note's "inverter plates 140 V" cannot hold on a 275 V
// supply with a 47k tail (it would leave the valves about 10 V), so it is not
// used to fit anything.
#include "heads.h"

namespace sonora::native::amp {

namespace {

using dsp::assumed;
using dsp::capacitor;
using dsp::kGround;
using dsp::kInput;
using dsp::Node;
using dsp::pot;
using dsp::PotTaper;
using dsp::resistor;
using dsp::sourced;
using dsp::supply;

constexpr double kSupplyV = 275.0;  // preamp and inverter node

dsp::CircuitSpec input_stage() {
    constexpr Node g = 3, p = 4, k = 5, b = 6, g_other = 7, p_other = 8, top = 9, w = 10, br = 11;
    return {"input stage",
            {resistor(kInput, g, assumed(68e3)), resistor(g, kGround, assumed(1e6)),
             supply(b, sourced(kSupplyV)), resistor(b, p, sourced(220e3)),
             resistor(g_other, kGround, assumed(1e6)), resistor(b, p_other, assumed(220e3)),
             resistor(k, kGround, sourced(1.5e3)), capacitor(k, kGround, sourced(25e-6)),
             // The next cell's coupling, volume and bright, as the load.
             capacitor(p, top, sourced(500e-12)),
             pot(top, w, kGround, sourced(500e3), at(HeadKnob::Gain), PotTaper::Log),
             pot(top, br, br, assumed(10e6), at(HeadKnob::Bright), PotTaper::Linear),
             capacitor(br, w, sourced(100e-12))},
            2, {{g, p, k, {}}, {g_other, p_other, k, {}}}, 1, {p}};
}

dsp::CircuitSpec gain_follower_stack() {
    constexpr Node top = 3, w = 4, br = 5, p = 6, k = 7, b = 8, f = 9;
    constexpr Node treble_top = 10, slope = 11, treble_bottom = 12, bass_w = 13, out = 14;
    constexpr Node next_g = 15, next_j = 16;
    return {"gain stage, follower and stack",
            {capacitor(kInput, top, sourced(500e-12)),
             pot(top, w, kGround, sourced(500e3), at(HeadKnob::Gain), PotTaper::Log),
             pot(top, br, br, assumed(10e6), at(HeadKnob::Bright), PotTaper::Linear),
             capacitor(br, w, sourced(100e-12)),
             supply(b, sourced(kSupplyV)), resistor(b, p, sourced(100e3)),
             resistor(k, kGround, sourced(1.5e3)), resistor(f, kGround, sourced(56e3)),
             capacitor(f, treble_top, sourced(50e-12)), resistor(f, slope, sourced(100e3)),
             capacitor(slope, treble_bottom, sourced(22e-9)), capacitor(slope, bass_w, sourced(22e-9)),
             pot(treble_top, out, treble_bottom, sourced(1e6), at(HeadKnob::Treble), PotTaper::Log),
             // The bass pot's resistance from the treble pot's foot grows as
             // it is turned up, so the end it "reaches at 10" is the grounded
             // one. The fixed 10k from the wiper to that end is not a middle
             // control: it is as drawn.
             pot(kGround, bass_w, treble_bottom, sourced(1e6), at(HeadKnob::Bass), PotTaper::Log),
             resistor(bass_w, kGround, sourced(10e3)),
             // The inverter's input, its valve taken out.
             capacitor(out, next_g, assumed(47e-9)), resistor(next_g, next_j, sourced(1e6)),
             resistor(next_j, kGround, sourced(47e3))},
            2, {{w, p, k, {}}, {p, b, f, {}}}, 1, {out}};
}

dsp::CircuitSpec master() {
    constexpr Node w = 3;
    return {"master",
            {pot(kInput, w, kGround, assumed(1e6), at(HeadKnob::Master), PotTaper::Log)},
            0, {}, 1, {w}};
}

dsp::CircuitSpec inverter() {
    constexpr Node g1 = 3, g2 = 4, k = 5, j = 6, p1 = 7, p2 = 8, b = 9, o1 = 10, o2 = 11, cut = 12;
    return {"inverter",
            {capacitor(kInput, g1, assumed(47e-9)), capacitor(g2, kGround, assumed(47e-9)),
             resistor(g1, j, sourced(1e6)), resistor(g2, j, sourced(1e6)),
             resistor(k, j, sourced(1.2e3)), resistor(j, kGround, sourced(47e3)),
             supply(b, sourced(kSupplyV)), resistor(b, p1, sourced(100e3)), resistor(b, p2, sourced(100e3)),
             // Cut, 10 = most: the capacitor straight across the plates.
             capacitor(p1, cut, sourced(4.7e-9)),
             pot(cut, p2, p2, sourced(250e3), at(HeadKnob::Cut), PotTaper::Log),
             // The power stage's coupling and grid leaks, as the load.
             capacitor(p1, o1, sourced(100e-9)), resistor(o1, kGround, sourced(220e3)),
             capacitor(p2, o2, sourced(100e-9)), resistor(o2, kGround, sourced(220e3))},
            2, {{g1, p1, k, {}}, {g2, p2, k, {}}}, 2, {p1, p2}};
}

dsp::PowerStageSpec power_stage() {
    dsp::PowerStageSpec s;
    // The Koren-form EL84 set that circulates with SPICE libraries, taken from
    // memory and not fitted by us: nominal.
    s.device.mu = 21.29;
    s.device.ex = 1.24;
    s.device.kg1 = 401.7;
    s.device.kg2 = 4500.0;
    s.device.kp = 111.04;
    s.device.kvb = 17.9;
    s.device_origin = dsp::Origin::Assumed;
    s.tubes_per_side = 2;
    s.coupling_f = sourced(100e-9);
    s.grid_leak_ohms = sourced(220e3);
    s.grid_stop_ohms = sourced(1.5e3);
    s.screen_ohms = sourced(100.0);
    s.grid_current_ohms = assumed(1e3);
    s.bias_v = sourced(0.0);
    s.cathode_ohms = sourced(47.0);
    s.cathode_f = sourced(250e-6);
    s.transformer.plate_to_plate_ohms = sourced(4e3);
    s.transformer.primary_h = assumed(20.0);
    s.transformer.leakage_h = assumed(10e-3);
    s.transformer.winding_ohms = assumed(150.0);
    s.transformer.core_origin = dsp::Origin::Assumed;
    // Two 12 inch alnico speakers in an open back.
    s.load.nominal_ohms = assumed(16.0);
    s.load.r_coil = assumed(13.0);
    s.load.l_coil = assumed(1e-3);
    s.load.resonance_hz = assumed(75.0);
    s.load.q_mechanical = assumed(5.0);
    s.load.q_electrical = assumed(1.0);
    s.rail.idle_v = sourced(320.0);
    s.rail.screen_idle_v = assumed(320.0);
    s.rail.source_ohms = assumed(150.0);
    s.rail.reservoir_f = assumed(32e-6);
    s.feedback_tap = assumed(0.0);  // no loop: nothing reads it
    return s;
}

}  // namespace

HeadSpec chime(const HeadSwitches&) {
    HeadSpec h;
    h.cells = 3;
    h.cell[0] = input_stage();
    h.cell[1] = gain_follower_stack();
    h.cell[2] = master();
    h.inverter = inverter();
    h.power = power_stage();
    return h;
}

}  // namespace sonora::native::amp
