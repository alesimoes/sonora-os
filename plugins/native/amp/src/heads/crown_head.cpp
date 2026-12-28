// SPDX-License-Identifier: GPL-3.0-or-later
//
// Crown head: preamp gain and master. Note section 3, whose drawing prints no
// supply at the preamp. Its stack is the drawing's, which is not the older
// Crown voice's (that voice is voice_spec.cpp's and does not read this file).
//
// Sourced: preamp, couplings, stack, inverter, feedback resistors.
// Doubtful: the follower's supply, grid leaks of the power valves, the rails.
// Assumed: preamp and inverter supplies, bias, transformer, loudspeaker.
//
// Where the drawing and the note leave a reading open:
// - the preamp supply: 325 V puts the model on the printed 250 V / 2 V of the
//   first stage and 3 V on the second's cathode. The second's printed 220 V
//   plate does not follow from any supply that gives the other three.
// - presence: the 5k pot stands across the 4.7k, its wiper to ground through
//   100n, so at 10 the capacitor takes the treble out of the feedback node.
// - the drawing is the export with beam tetrodes; the European pentode is
//   what is played (note section 3).
#include <cmath>

#include "heads.h"

namespace sonora::native::amp {
namespace {

using namespace dsp;

constexpr std::uint8_t kGain = at(HeadKnob::Gain);
constexpr std::uint8_t kBass = at(HeadKnob::Bass);
constexpr std::uint8_t kMiddle = at(HeadKnob::Middle);
constexpr std::uint8_t kTreble = at(HeadKnob::Treble);
constexpr std::uint8_t kPresence = at(HeadKnob::Presence);
constexpr std::uint8_t kMaster = at(HeadKnob::Master);

constexpr double kPreampSupplyV = 325.0;

// The high jack, the first stage and, as its load, the coupling and the gain pot.
CircuitSpec input_stage() {
    constexpr Node g = 3, p = 4, k = 5, b = 6, q = 7, y = 8, w = 9;
    return {"input stage",
            {resistor(kInput, kGround, sourced(1e6)), resistor(kInput, g, sourced(68e3)),
             supply(b, assumed(kPreampSupplyV)), resistor(b, p, sourced(100e3)),
             resistor(k, kGround, sourced(2.7e3)), capacitor(k, kGround, sourced(0.68e-6)),
             // load
             capacitor(p, q, sourced(22e-9)), resistor(q, y, sourced(470e3)), capacitor(q, y, sourced(470e-12)),
             pot(y, w, kGround, sourced(1e6), kGain, PotTaper::Log), capacitor(y, w, sourced(1e-9))},
            5, 1, {{g, p, k, {}}}, 1, {p}};
}

// The gain pot with its bright capacitor, then the stage biased near cut-off.
CircuitSpec cold_stage() {
    constexpr Node x = 3, y = 4, g = 5, p = 6, k = 7, b = 8, q = 9, h = 10;
    return {"cold stage",
            {capacitor(kInput, x, sourced(22e-9)), resistor(x, y, sourced(470e3)), capacitor(x, y, sourced(470e-12)),
             pot(y, g, kGround, sourced(1e6), kGain, PotTaper::Log), capacitor(y, g, sourced(1e-9)),
             supply(b, assumed(kPreampSupplyV)), resistor(b, p, sourced(100e3)),
             resistor(k, kGround, sourced(10e3)),
             // load
             capacitor(p, q, sourced(22e-9)), resistor(q, h, sourced(470e3)), capacitor(q, h, sourced(470e-12)),
             resistor(h, kGround, sourced(470e3))},
            4, 1, {{g, p, k, {}}}, 1, {p}};
}

// The third stage and its follower, direct-coupled; the follower's load is the
// stack, the master and the inverter's grid.
CircuitSpec follower_pair() {
    constexpr Node x = 3, g = 4, p = 5, k = 6, b = 7, f = 8;
    constexpr Node a = 9, s = 10, c = 11, e = 12, m = 13, t = 14, v = 15, h = 16;
    return {"stage and follower",
            {capacitor(kInput, x, sourced(22e-9)), resistor(x, g, sourced(470e3)), capacitor(x, g, sourced(470e-12)),
             resistor(g, kGround, sourced(470e3)), supply(b, doubtful(300)), resistor(b, p, sourced(100e3)),
             resistor(k, kGround, sourced(820)), resistor(f, kGround, sourced(100e3)),
             // load
             resistor(f, s, sourced(33e3)), capacitor(f, a, sourced(500e-12)),
             pot(a, t, c, sourced(250e3), kTreble, PotTaper::Linear), capacitor(s, c, sourced(22e-9)),
             pot(c, c, e, sourced(1e6), kBass, PotTaper::Log), capacitor(s, m, sourced(22e-9)),
             pot(e, m, kGround, sourced(25e3), kMiddle, PotTaper::Linear),
             pot(t, v, kGround, sourced(1e6), kMaster, PotTaper::Log), capacitor(v, h, sourced(22e-9)),
             resistor(h, kGround, sourced(1e6))},
            10, 2, {{g, p, k, {}}, {p, b, f, {}}}, 1, {f}};
}

// Stack, master and the long-tailed pair with the loop's parts in its tail.
// Output 0 is the plate of the driven grid. The node table is full, so the two
// couplings and grid leaks of the power valves are written as their
// differential equivalent, 11n and 300k from plate to plate: the same current
// for the plates' anti-phase signal.
CircuitSpec inverter_cell() {
    constexpr Node a = 3, s = 4, c = 5, e = 6, m = 7, t = 8, v = 9;
    constexpr Node g = 10, k = 11, j = 12, fb = 13, w = 14, g2 = 15, p = 16, p2 = 17, b = 18, l = 19;
    return {"inverter",
            {resistor(kInput, s, sourced(33e3)), capacitor(kInput, a, sourced(500e-12)),
             pot(a, t, c, sourced(250e3), kTreble, PotTaper::Linear), capacitor(s, c, sourced(22e-9)),
             pot(c, c, e, sourced(1e6), kBass, PotTaper::Log), capacitor(s, m, sourced(22e-9)),
             pot(e, m, kGround, sourced(25e3), kMiddle, PotTaper::Linear),
             pot(t, v, kGround, sourced(1e6), kMaster, PotTaper::Log), capacitor(v, g, sourced(22e-9)),
             resistor(g, j, sourced(1e6)), resistor(g2, j, sourced(1e6)), resistor(k, j, sourced(470)),
             resistor(j, fb, sourced(10e3)), resistor(fb, kGround, sourced(4.7e3)),
             pot(fb, w, kGround, sourced(5e3), kPresence, PotTaper::Linear), capacitor(w, kGround, sourced(100e-9)),
             resistor(kFeedback, fb, sourced(100e3)), capacitor(g2, fb, sourced(100e-9)),
             supply(b, assumed(350)), resistor(b, p, sourced(82e3)), resistor(b, p2, sourced(100e3)),
             capacitor(p, p2, assumed(47e-12)),
             // load
             capacitor(p, l, doubtful(11e-9)), resistor(l, p2, doubtful(300e3))},
            2, 2, {{g, p, k, {}}, {g2, p2, k, {}}}, 2, {p, p2}};
}

// Two valves a side, fixed bias, the 8 ohm tap of a transformer whose 16 ohm
// winding carries the cabinet.
PowerStageSpec power_stage() {
    PowerStageSpec s;
    const PowerTube tube = tube_el34();
    s.device = tube.device;
    s.device_origin = tube.origin;
    s.tubes_per_side = 2;
    s.coupling_f = sourced(22e-9);
    s.grid_leak_ohms = doubtful(150e3);
    s.grid_stop_ohms = sourced(1.5e3);
    s.screen_ohms = sourced(1e3);
    s.grid_current_ohms = assumed(2e3);
    s.bias_v = assumed(-46);
    s.cathode_ohms = sourced(0);
    s.cathode_f = sourced(0);
    s.transformer.plate_to_plate_ohms = assumed(1.7e3);
    s.transformer.primary_h = assumed(12);
    s.transformer.leakage_h = assumed(6e-3);
    s.transformer.winding_ohms = assumed(60);
    // Saturation at Lc Ms = 3.2 Vs: a full-power primary at about 30 Hz.
    s.transformer.core.l_core = 0.04;
    s.load.nominal_ohms = sourced(16);
    s.load.r_coil = assumed(12.5);
    s.load.l_coil = assumed(1e-3);
    s.load.resonance_hz = assumed(110);
    s.load.q_mechanical = assumed(8);
    s.load.q_electrical = assumed(1.2);
    s.rail.idle_v = doubtful(482);
    s.rail.screen_idle_v = doubtful(478);
    s.rail.source_ohms = assumed(80);
    s.rail.reservoir_f = assumed(100e-6);
    s.feedback_tap = sourced(std::sqrt(8.0 / 16.0));
    return s;
}

}  // namespace

HeadSpec crown_head(const HeadSwitches&) {
    HeadSpec h;
    h.cells = 3;
    h.cell[0] = input_stage();
    h.cell[1] = cold_stage();
    h.cell[2] = follower_pair();
    h.inverter = inverter_cell();
    h.power = power_stage();
    return h;
}

}  // namespace sonora::native::amp
