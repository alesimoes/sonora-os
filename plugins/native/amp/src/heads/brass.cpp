// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass: two volumes and no master. Note section 2 (values), section "Tone
// stacks" and ADR-0417.
//
// Cascade off is the unmodified two-channel amplifier with both inputs fed by
// the guitar ("jumpered"): the bright and the normal stage side by side, mixed
// into the second valve. Cascade on is the modification: bright stage into the
// normal one, with the coupling the note chooses (none is published).
//
// Sourced: every stage, stack, inverter, power valve network, feedback.
// Assumed: cascade coupling, all supply volts, transformer, core, speaker
// coil and resonance, fixed bias.
//
// Phase, for whoever writes the power stage: the inverter's output 0 (plate A)
// is the plate in phase with the guitar (the 100k side, second grid), and the
// load must be positive when plate A rises for the 47k loop to be negative
// feedback. test_head_brass.cpp checks it.
#include <cmath>

#include "heads.h"

namespace sonora::native::amp {
namespace {

using namespace dsp;

constexpr double kPreampV = 300.0;    // first valve's node
constexpr double kDriverV = 330.0;    // second valve and follower
constexpr double kInverterV = 400.0;
// What the next grid draws through its Miller capacitance (2.4 pF times a
// stage gain of about 55): without it in the copied load the cut would leave a
// plate unloaded by more than 1 dB at 8 kHz.
constexpr double kMillerF = 135e-12;

constexpr std::uint8_t kVol1 = at(HeadKnob::Gain);
constexpr std::uint8_t kVol2 = at(HeadKnob::Gain2);

// Unmodified amplifier: both first halves into one mixing node. Its source
// impedance is put back in series with the next grid (mixed_driver).
CircuitSpec both_channels() {
    constexpr Node b = 3, g1 = 4, k1 = 5, p1 = 6, g2 = 7, k2 = 8, p2 = 9;
    constexpr Node w1 = 10, t2 = 11, w2 = 12, c1 = 13, mix = 14;
    return {"both channels",
            {// Inputs: a jack resistor and a 68k stopper per channel.
             resistor(kInput, kGround, sourced(1e6)), supply(b, assumed(kPreampV)),
             // Bright.
             resistor(kInput, g1, sourced(68e3)), resistor(b, p1, sourced(100e3)),
             resistor(k1, kGround, sourced(2.7e3)), capacitor(k1, kGround, sourced(0.68e-6)),
             capacitor(p1, c1, sourced(2.2e-9)), pot(c1, w1, kGround, sourced(1e6), kVol1, PotTaper::Log),
             capacitor(c1, w1, sourced(5e-9)), resistor(w1, mix, sourced(470e3)),
             capacitor(w1, mix, sourced(500e-12)),
             // Normal.
             resistor(kInput, g2, sourced(68e3)), resistor(b, p2, sourced(100e3)),
             resistor(k2, kGround, sourced(820.0)), capacitor(k2, kGround, sourced(250e-6)),
             capacitor(p2, t2, sourced(22e-9)), pot(t2, w2, kGround, sourced(1e6), kVol2, PotTaper::Log),
             resistor(w2, mix, sourced(470e3))},
            0, 2, {{g1, p1, k1, {}}, {g2, p2, k2, {}}}, 1, {mix}};
}

// The modification's first stage, loaded by the network into the second.
CircuitSpec cascade_first() {
    constexpr Node b = 3, g = 4, p = 5, k = 6, t = 7, w = 8, x = 9;
    return {"first stage",
            {resistor(kInput, kGround, sourced(1e6)), resistor(kInput, g, sourced(68e3)),
             supply(b, assumed(kPreampV)), resistor(b, p, sourced(100e3)), resistor(k, kGround, sourced(2.7e3)),
             capacitor(k, kGround, sourced(0.68e-6)),
             // Copy of the second stage's network.
             capacitor(p, t, assumed(22e-9)), pot(t, w, kGround, assumed(1e6), kVol1, PotTaper::Log),
             resistor(w, x, assumed(470e3)), capacitor(w, x, assumed(470e-12)),
             capacitor(x, kGround, assumed(kMillerF))},
            5, 1, {{g, p, k, {}}}, 1, {p}};
}

CircuitSpec cascade_second() {
    constexpr Node b = 3, t = 4, w = 5, g = 6, p = 7, k = 8, t2 = 9, w2 = 10, x = 11;
    return {"second stage",
            {capacitor(kInput, t, assumed(22e-9)), pot(t, w, kGround, assumed(1e6), kVol1, PotTaper::Log),
             resistor(w, g, assumed(470e3)), capacitor(w, g, assumed(470e-12)), supply(b, assumed(kPreampV)),
             resistor(b, p, sourced(100e3)), resistor(k, kGround, sourced(820.0)),
             capacitor(k, kGround, assumed(0.68e-6)),
             // Copy of the driver's network.
             capacitor(p, t2, assumed(22e-9)), pot(t2, w2, kGround, assumed(1e6), kVol2, PotTaper::Log),
             resistor(w2, x, assumed(470e3)), capacitor(w2, x, assumed(500e-12)),
             capacitor(x, kGround, assumed(kMillerF))},
            5, 1, {{g, p, k, {}}}, 1, {p}};
}

// Gain stage and direct-coupled follower. `front` puts the previous network
// (from kInput to the grid g) in; the load is a copy of the tone stack and of
// the inverter's input.
CircuitSpec driver(const Part* front, std::uint32_t front_count) {
    constexpr Node b = 3, g = 4, p = 5, k = 6, f = 7;
    constexpr Node a = 8, s = 9, c = 10, e = 11, wm = 12, o = 13, x = 14;
    CircuitSpec spec;
    spec.name = "driver and follower";
    std::uint32_t n = 0;
    for (std::uint32_t i = 0; i < front_count; ++i) spec.part[n++] = front[i];
    const Part own[] = {
        supply(b, assumed(kDriverV)), resistor(b, p, sourced(100e3)), resistor(k, kGround, sourced(820.0)),
        capacitor(k, kGround, sourced(0.68e-6)), resistor(f, kGround, sourced(100e3)),
        // Load copy.
        capacitor(f, a, sourced(500e-12)), pot(a, o, c, sourced(250e3), at(HeadKnob::Treble), PotTaper::Linear),
        resistor(f, s, sourced(33e3)), capacitor(s, c, sourced(22e-9)),
        pot(c, c, e, sourced(1e6), at(HeadKnob::Bass), PotTaper::Log),
        pot(e, wm, kGround, sourced(25e3), at(HeadKnob::Middle), PotTaper::Linear),
        capacitor(s, wm, sourced(22e-9)), capacitor(o, x, sourced(22e-9)), resistor(x, kGround, sourced(1e6))};
    for (const Part& part : own) spec.part[n++] = part;
    spec.load_parts = 9;
    spec.triodes = 2;
    spec.triode[0] = {g, p, k, {}};
    spec.triode[1] = {p, b, f, {}};
    spec.outputs = 1;
    spec.output[0] = f;
    return spec;
}

CircuitSpec cascade_driver() {
    constexpr Node g = 4, t = 15, w = 16;
    const Part front[] = {
        capacitor(kInput, t, assumed(22e-9)), pot(t, w, kGround, assumed(1e6), kVol2, PotTaper::Log),
        resistor(w, g, assumed(470e3)), capacitor(w, g, assumed(500e-12))};
    return driver(front, 4);
}

// The mixing node's Thevenin impedance, 470k beside 470k || 500p: it limits
// the grid current as the two mixing resistors do. Pot resistance left out.
CircuitSpec mixed_driver() {
    constexpr Node g = 4;
    const Part front[] = {resistor(kInput, g, assumed(235e3)), capacitor(kInput, g, assumed(500e-12))};
    return driver(front, 2);
}

// Tone stack, long-tailed pair and the feedback into its tail. Presence
// shunts the feedback node to ground through 100n.
CircuitSpec inverter() {
    constexpr Node a = 3, s = 4, c = 5, e = 6, wm = 7, o = 8;
    constexpr Node g1 = 9, g2 = 10, k = 11, j = 12, f = 13, pw = 14, b = 15, p1 = 16, p2 = 17, l1 = 18, l2 = 19;
    return {"tone stack and inverter",
            {capacitor(kInput, a, sourced(500e-12)),
             pot(a, o, c, sourced(250e3), at(HeadKnob::Treble), PotTaper::Linear),
             resistor(kInput, s, sourced(33e3)), capacitor(s, c, sourced(22e-9)),
             pot(c, c, e, sourced(1e6), at(HeadKnob::Bass), PotTaper::Log),
             pot(e, wm, kGround, sourced(25e3), at(HeadKnob::Middle), PotTaper::Linear),
             capacitor(s, wm, sourced(22e-9)), capacitor(o, g1, sourced(22e-9)),
             resistor(g1, j, sourced(1e6)), resistor(g2, j, sourced(1e6)), resistor(k, j, sourced(470.0)),
             resistor(j, f, sourced(10e3)),
             pot(f, pw, kGround, sourced(5e3), at(HeadKnob::Presence), PotTaper::Linear),
             capacitor(pw, kGround, sourced(100e-9)), resistor(kFeedback, f, sourced(47e3)),
             capacitor(g2, f, sourced(100e-9)), supply(b, assumed(kInverterV)), resistor(b, p1, sourced(82e3)),
             resistor(b, p2, sourced(100e3)), capacitor(p1, p2, sourced(47e-12)),
             // Copy of the power valves' coupling.
             capacitor(p1, l1, sourced(22e-9)), resistor(l1, kGround, doubtful(220e3)),
             capacitor(p2, l2, sourced(22e-9)), resistor(l2, kGround, doubtful(220e3))},
            4, 2, {{g1, p1, k, {}}, {g2, p2, k, {}}}, 2, {p2, p1}};
}

PowerStageSpec power() {
    const PowerTube valve = tube_el34();
    PowerStageSpec s;
    s.device = valve.device;
    s.device_origin = valve.origin;
    s.tubes_per_side = 2;
    s.coupling_f = sourced(22e-9);
    s.grid_leak_ohms = doubtful(220e3);
    s.grid_stop_ohms = sourced(5.6e3);
    s.screen_ohms = sourced(1e3);
    s.grid_current_ohms = assumed(1e3);
    s.bias_v = assumed(-40.0);
    s.cathode_ohms = assumed(0.0);
    s.cathode_f = assumed(0.0);
    // No transformer data is published: a 100 W four-valve output's figures.
    s.transformer.plate_to_plate_ohms = assumed(1.75e3);
    s.transformer.primary_h = assumed(20.0);
    s.transformer.leakage_h = assumed(5e-3);
    s.transformer.winding_ohms = assumed(60.0);
    // Four 25 W 16 ohm speakers in series-parallel, closed box.
    s.load.nominal_ohms = sourced(16.0);
    s.load.r_coil = assumed(12.8);
    s.load.l_coil = assumed(0.9e-3);
    s.load.resonance_hz = assumed(110.0);
    s.load.q_mechanical = assumed(5.0);
    s.load.q_electrical = assumed(0.7);
    s.rail.idle_v = assumed(490.0);
    s.rail.screen_idle_v = assumed(480.0);
    s.rail.source_ohms = assumed(80.0);
    s.rail.reservoir_f = doubtful(50e-6);
    // The 8 ohm tap with 16 ohm on the output: sqrt(8 / 16).
    s.feedback_tap = sourced(std::sqrt(0.5));
    return s;
}

}  // namespace

HeadSpec brass(const HeadSwitches& s) {
    HeadSpec h;
    if (s.cascade) {
        h.cells = 3;
        h.cell[0] = cascade_first();
        h.cell[1] = cascade_second();
        h.cell[2] = cascade_driver();
    } else {
        h.cells = 2;
        h.cell[0] = both_channels();
        h.cell[1] = mixed_driver();
    }
    h.inverter = inverter();
    h.power = power();
    return h;
}

}  // namespace sonora::native::amp
