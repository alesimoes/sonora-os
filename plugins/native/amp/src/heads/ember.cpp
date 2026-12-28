// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ember: one channel, four gain stages, a pair of small pentodes. Note section 9.
// Sourced: its make-up only (four stages, two pentodes, gain, bass, middle,
// treble, master, two output powers). No drawing of this amplifier was found,
// so EVERY value here is assumed(), including those the note lists for the
// power end of an earlier relative (marked A there).
//
//   in > V1 > gain > V2 > V3 (cold) > V4 > tone stack > master > long tail pair
//
// No feedback loop: the relative's note lists none, so there is no presence
// control either and the output follows the loudspeaker's impedance.
//
// Our choices: the master sits ahead of the inverter, because PowerStageSpec
// owns the coupling capacitors and grid leaks that a control behind it would
// cut into. Half power lowers both rails; how the unit does it is not known.
#include "heads.h"

namespace sonora::native::amp {

namespace {

using namespace dsp;

constexpr double kPreampV = 270.0;

// The 12AX7 is TriodeDevice's default.
constexpr TriodeAt triode_at(Node g, Node p, Node k) noexcept { return {g, p, k, {}}; }

CircuitSpec input_stage() {
    constexpr Node g = 3, p = 4, k = 5, bp = 6, x = 7;
    return {"input stage",
            {resistor(kInput, g, assumed(68e3)), resistor(g, kGround, assumed(1e6)),
             supply(bp, assumed(kPreampV)), resistor(bp, p, assumed(100e3)),
             resistor(k, kGround, assumed(1.5e3)), capacitor(k, kGround, assumed(1e-6)),
             // load: the gain pot, whole, behind its coupling capacitor
             capacitor(p, x, assumed(2.2e-9)), resistor(x, kGround, assumed(1e6))},
            2, 1, {triode_at(g, p, k)}, 1, {p}};
}

CircuitSpec gain_stage() {
    constexpr Node n = 3, w = 4, g = 5, p = 6, k = 7, bp = 8, x = 9, y = 10;
    return {"gain stage",
            {capacitor(kInput, n, assumed(2.2e-9)),
             pot(n, w, kGround, assumed(1e6), at(HeadKnob::Gain), PotTaper::Log),
             resistor(w, g, assumed(10e3)), supply(bp, assumed(kPreampV)), resistor(bp, p, assumed(100e3)),
             resistor(k, kGround, assumed(1.8e3)), capacitor(k, kGround, assumed(1e-6)),
             // load: the third stage's divider
             capacitor(p, x, assumed(22e-9)), resistor(x, y, assumed(470e3)), capacitor(x, y, assumed(470e-12)),
             resistor(y, kGround, assumed(470e3))},
            4, 1, {triode_at(g, p, k)}, 1, {p}};
}

// A large unbypassed cathode resistor: it cuts off on one side only.
CircuitSpec cold_stage() {
    constexpr Node x = 3, g = 4, p = 5, k = 6, bp = 7, y = 8, z = 9;
    return {"cold stage",
            {capacitor(kInput, x, assumed(22e-9)), resistor(x, g, assumed(470e3)),
             capacitor(x, g, assumed(470e-12)), resistor(g, kGround, assumed(470e3)),
             supply(bp, assumed(kPreampV)), resistor(bp, p, assumed(100e3)), resistor(k, kGround, assumed(10e3)),
             // load: the fourth stage's series resistor and grid leak
             capacitor(p, y, assumed(22e-9)), resistor(y, z, assumed(470e3)), resistor(z, kGround, assumed(1e6))},
            3, 1, {triode_at(g, p, k)}, 1, {p}};
}

// The tone stack from `in` to `out`, on the six parts' own nodes. It is in two
// cells (as the fourth stage's load and ahead of the inverter), so it is
// written once.
struct StackNodes {
    Node a, b, c, e, mw, out;
};
constexpr std::uint32_t kStackParts = 7;

void put_stack(Part* to, Node in, const StackNodes& s) {
    const Part parts[kStackParts] = {
        capacitor(in, s.a, assumed(500e-12)),
        resistor(in, s.b, assumed(33e3)),
        capacitor(s.b, s.c, assumed(22e-9)),
        capacitor(s.b, s.mw, assumed(22e-9)),
        pot(s.a, s.out, s.c, assumed(250e3), at(HeadKnob::Treble), PotTaper::Linear),
        pot(s.c, s.c, s.e, assumed(1e6), at(HeadKnob::Bass), PotTaper::Log),
        pot(s.e, s.mw, kGround, assumed(25e3), at(HeadKnob::Middle), PotTaper::Linear),
    };
    for (std::uint32_t i = 0; i < kStackParts; ++i) to[i] = parts[i];
}

// The tone stack hangs on this stage's plate with no follower to drive it, and
// costs about 5 dB of the valve's gain, so the grid network gives up as little
// as it can: 470k in series still limits grid current, a 1M leak leaves 0.68 of
// the cold stage's signal (-3.3 dB, against -6 dB with a 470k leak).
CircuitSpec driver_stage() {
    constexpr Node x = 3, g = 4, p = 5, k = 6, bp = 7;
    CircuitSpec c{"driver stage",
                  {capacitor(kInput, x, assumed(22e-9)), resistor(x, g, assumed(470e3)),
                   resistor(g, kGround, assumed(1e6)), supply(bp, assumed(kPreampV)),
                   resistor(bp, p, assumed(100e3)), resistor(k, kGround, assumed(1.5e3)),
                   capacitor(k, kGround, assumed(1e-6))},
                  kStackParts + 1, 1, {triode_at(g, p, k)}, 1, {p}};
    const StackNodes s{8, 9, 10, 11, 12, 13};
    put_stack(c.part + 7, p, s);
    c.part[7 + kStackParts] = resistor(s.out, kGround, assumed(500e3));  // the master, whole
    return c;
}

CircuitSpec inverter() {
    constexpr StackNodes s{3, 4, 5, 6, 7, 8};
    constexpr Node w = 9, ga = 10, gb = 11, k = 12, t = 13, bp = 14, pa = 15, pb = 16, xa = 17, xb = 18;
    CircuitSpec c{"inverter", {}, 4, 2, {triode_at(ga, pa, k), triode_at(gb, pb, k)}, 2, {pa, pb}};
    put_stack(c.part, kInput, s);
    const Part rest[] = {
        pot(s.out, w, kGround, assumed(500e3), at(HeadKnob::Master), PotTaper::Log),
        capacitor(w, ga, assumed(22e-9)),
        resistor(ga, t, assumed(1e6)),
        resistor(gb, t, assumed(1e6)),
        capacitor(gb, kGround, assumed(100e-9)),
        resistor(k, t, assumed(1.2e3)),
        resistor(t, kGround, assumed(47e3)),
        supply(bp, assumed(280)),
        resistor(bp, pa, assumed(100e3)),
        resistor(bp, pb, assumed(100e3)),
        // load: the power valves' coupling capacitors and grid leaks
        capacitor(pa, xa, assumed(100e-9)),
        resistor(xa, kGround, assumed(220e3)),
        capacitor(pb, xb, assumed(100e-9)),
        resistor(xb, kGround, assumed(220e3)),
    };
    std::uint32_t n = kStackParts;
    for (const Part& part : rest) c.part[n++] = part;
    return c;
}

PowerStageSpec power_stage(bool half_power) {
    PowerStageSpec p;
    const PowerTube tube = tube_el84();
    p.device = tube.device;
    p.device_origin = tube.origin;
    p.tubes_per_side = 1;
    p.coupling_f = assumed(100e-9);
    p.grid_leak_ohms = assumed(220e3);
    p.grid_stop_ohms = assumed(1.5e3);
    p.screen_ohms = assumed(470);
    p.grid_current_ohms = assumed(2e3);
    p.bias_v = assumed(0);
    p.cathode_ohms = assumed(120);
    p.cathode_f = assumed(220e-6);
    p.transformer.plate_to_plate_ohms = assumed(8e3);
    p.transformer.primary_h = assumed(15);
    p.transformer.leakage_h = assumed(30e-3);
    p.transformer.winding_ohms = assumed(300);
    p.transformer.winding_f = assumed(0.5e-9);
    p.load.nominal_ohms = assumed(16);
    // Rails at 0.77 of full: about half the power, the valves' bias following.
    p.rail.idle_v = assumed(half_power ? 230 : 300);
    p.rail.screen_idle_v = assumed(half_power ? 225 : 290);
    p.rail.source_ohms = assumed(150);
    p.rail.reservoir_f = assumed(47e-6);
    p.feedback_tap = assumed(0);
    return p;
}

}  // namespace

HeadSpec ember(const HeadSwitches& s) {
    HeadSpec h;
    h.cells = 4;
    h.cell[0] = input_stage();
    h.cell[1] = gain_stage();
    h.cell[2] = cold_stage();
    h.cell[3] = driver_stage();
    h.inverter = inverter();
    h.power = power_stage(s.half_power);
    return h;
}

}  // namespace sonora::native::amp
