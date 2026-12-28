// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bulwark: three channels, rhythm and lead sharing one tone stack, big beam
// tetrodes. Note section 8.
// Sourced: only its make-up (stages a channel, tubes, power, what the controls
// do). Assumed: every component value.
//
//   clean:  input+follower -> stack, volume, recovery, master -> inverter
//   rhythm: input -> second -> [boost] -> third+follower
//   lead:     -> stack, master, recovery -> inverter
//
// No drawing is published, so the topology is the textbook one (cathode-
// follower-driven tone stack, long-tailed pair, loop with presence in its
// tail and depth in its series arm) and nothing here may be presented as that
// amplifier's circuit. The boost stage is on rhythm and lead only.
#include <algorithm>

#include "heads.h"

namespace sonora::native::amp {

namespace {

using namespace dsp;

constexpr std::uint8_t knob(HeadKnob k) noexcept { return at(k); }

// Appends parts to a cell; a cell that would overflow keeps its last part and
// is caught by the suite's part count.
struct Cell {
    CircuitSpec spec;
    std::uint32_t parts = 0;
    bool in_load = false;

    explicit Cell(const char* name) { spec.name = name; }
    void add(const Part& p) {
        if (parts >= kMaxParts) return;
        spec.part[parts++] = p;
        spec.load_parts += in_load;
    }
    // What is added from here on is the copy of the next network (load_parts).
    void load() { in_load = true; }
    void valve(Node grid, Node plate, Node cathode, const TriodeDevice& d = {}) {
        spec.triode[spec.triodes++] = {grid, plate, cathode, d};
    }
    void out(Node n) {
        spec.output[0] = n;
        spec.outputs = 1;
    }
};

// What stands between a plate and the next grid. The cell that drives it
// carries a copy of it as its load, so both come from this one table.
struct Coupling {
    double c, series, shunt;  // series 0: none
};
constexpr Coupling kToGain = {22e-9, 0.0, 1e6};  // the shunt is the gain pot
constexpr Coupling kToInverter = {22e-9, 0.0, 1e6};

// from --c--+--series--+ (returns this node: the grid)
//           |          |
//                    shunt
Node couple(Cell& cell, const Coupling& k, Node from, Node first_free) {
    Node n = first_free;
    cell.add(capacitor(from, n, assumed(k.c)));
    if (k.series > 0.0) {
        cell.add(resistor(n, static_cast<Node>(n + 1), assumed(k.series)));
        ++n;
    }
    cell.add(resistor(n, kGround, assumed(k.shunt)));
    return n;
}

struct Stage {
    const char* name;
    Coupling in;
    double plate, cathode, bypass;  // bypass 0: none
};
constexpr double kPreSupply = 350.0;

// grid -> common-cathode triode. Returns the plate.
Node common_cathode(Cell& cell, const Stage& s, Node grid, Node first_free) {
    const Node b = first_free, p = static_cast<Node>(b + 1), k = static_cast<Node>(b + 2);
    cell.add(supply(b, assumed(kPreSupply)));
    cell.add(resistor(b, p, assumed(s.plate)));
    cell.add(resistor(k, kGround, assumed(s.cathode)));
    if (s.bypass > 0.0) cell.add(capacitor(k, kGround, assumed(s.bypass)));
    cell.valve(grid, p, k);
    return p;
}

// A direct-coupled follower on `plate`; returns its cathode.
Node follower(Cell& cell, Node plate, Node first_free) {
    const Node b = first_free, k = static_cast<Node>(b + 1);
    cell.add(supply(b, assumed(kPreSupply)));
    cell.add(resistor(k, kGround, assumed(100e3)));
    cell.valve(plate, b, k);
    return k;
}

struct StackValues {
    double slope, c_treble, c_bass, c_mid, treble, bass, mid;
    HeadKnob knob_treble, knob_bass, knob_mid;
};
constexpr StackValues kCleanStack = {100e3, 250e-12, 100e-9, 47e-9, 250e3, 250e3, 10e3,
                                     HeadKnob::Treble, HeadKnob::Bass, HeadKnob::Middle};
// Rhythm's knobs, which lead shares.
constexpr StackValues kDriveStack = {47e3, 500e-12, 22e-9, 22e-9, 250e3, 1e6, 25e3,
                                     HeadKnob::Treble2, HeadKnob::Bass2, HeadKnob::Middle2};

// The passive stack driven at `in`; returns the treble wiper.
Node tone_stack(Cell& cell, const StackValues& v, Node in, Node first_free) {
    const Node t = first_free, s = static_cast<Node>(t + 1), x = static_cast<Node>(t + 2),
               y = static_cast<Node>(t + 3), wm = static_cast<Node>(t + 4), o = static_cast<Node>(t + 5);
    cell.add(capacitor(in, t, assumed(v.c_treble)));
    cell.add(resistor(in, s, assumed(v.slope)));
    cell.add(capacitor(s, x, assumed(v.c_bass)));
    cell.add(capacitor(s, wm, assumed(v.c_mid)));
    cell.add(pot(t, o, x, assumed(v.treble), knob(v.knob_treble), PotTaper::Linear));
    cell.add(pot(x, x, y, assumed(v.bass), knob(v.knob_bass), PotTaper::Log));
    cell.add(pot(y, wm, kGround, assumed(v.mid), knob(v.knob_mid), PotTaper::Linear));
    return o;
}

constexpr Stage kInputStage = {"input stage", {}, 100e3, 1.5e3, 22e-6};
constexpr Value kGridStop = assumed(68e3);
constexpr double kVolume = 1e6;

// The input valve, from the jack.
Node input_triode(Cell& cell, const Stage& s) {
    constexpr Node g = 3;
    cell.add(resistor(kInput, g, kGridStop));
    cell.add(resistor(g, kGround, assumed(1e6)));
    return common_cathode(cell, s, g, 4);  // nodes 4..6
}

CircuitSpec clean_input() {
    Cell cell("input stage and follower");
    const Node p = input_triode(cell, kInputStage);
    const Node f = follower(cell, p, 7);                    // 7, 8
    cell.load();
    const Node o = tone_stack(cell, kCleanStack, f, 9);     // 9..14
    cell.add(resistor(o, kGround, assumed(kVolume)));       // the volume pot's copy
    cell.out(f);
    return cell.spec;
}

// Stack, the pot after it, the recovery valve. On clean the pot is its volume
// and a master follows the valve; on the others the pot is the master.
CircuitSpec recovery(const StackValues& stack, HeadKnob after_stack, bool master_after, HeadKnob master) {
    Cell cell("stack and recovery");
    const Node o = tone_stack(cell, stack, kInput, 3);  // 3..8
    constexpr Node w = 9, g = 10;
    cell.add(pot(o, w, kGround, assumed(kVolume), knob(after_stack), PotTaper::Log));
    cell.add(resistor(w, g, assumed(10e3)));
    const Stage s = {"recovery", {}, 100e3, 1.5e3, 1e-6};
    const Node p = common_cathode(cell, s, g, 11);  // 11..13
    if (!master_after) {
        cell.load();
        couple(cell, kToInverter, p, 14);
        cell.out(p);
        return cell.spec;
    }
    constexpr Node top = 14, wiper = 15;
    cell.add(capacitor(p, top, assumed(22e-9)));
    cell.add(pot(top, wiper, kGround, assumed(1e6), knob(master), PotTaper::Log));
    cell.load();
    couple(cell, kToInverter, wiper, 16);
    cell.out(wiper);
    return cell.spec;
}

struct Drive {
    Stage input, second, boost, third;
    HeadKnob gain;
    double bright;  // across the gain pot
};
constexpr Drive kRhythm = {
    {"input stage", {}, 100e3, 2.7e3, 0.68e-6},
    {"second stage", kToGain, 100e3, 2.7e3, 0.68e-6},
    {"boost stage", {22e-9, 470e3, 220e3}, 100e3, 1.8e3, 1e-6},
    {"third stage and follower", {22e-9, 470e3, 220e3}, 100e3, 4.7e3, 0.0},
    HeadKnob::Gain2, 220e-12,
};
constexpr Drive kLead = {
    {"input stage", {}, 100e3, 1.5e3, 1e-6},
    {"second stage", kToGain, 220e3, 1.8e3, 1e-6},
    {"boost stage", {22e-9, 470e3, 330e3}, 100e3, 1.5e3, 1e-6},
    {"third stage and follower", {2.2e-9, 470e3, 470e3}, 100e3, 2.2e3, 1e-6},
    HeadKnob::Gain3, 500e-12,
};

CircuitSpec drive_input(const Drive& d) {
    Cell cell(d.input.name);
    const Node p = input_triode(cell, d.input);
    cell.load();
    couple(cell, kToGain, p, 7);
    cell.out(p);
    return cell.spec;
}

// The gain pot and the valve it feeds; `next` loads the plate.
CircuitSpec drive_second(const Drive& d, const Coupling& next) {
    Cell cell(d.second.name);
    constexpr Node top = 3, w = 4, g = 5;
    cell.add(capacitor(kInput, top, assumed(kToGain.c)));
    cell.add(pot(top, w, kGround, assumed(kToGain.shunt), knob(d.gain), PotTaper::Log));
    cell.add(capacitor(top, w, assumed(d.bright)));
    cell.add(resistor(w, g, assumed(10e3)));
    const Node p = common_cathode(cell, d.second, g, 6);  // 6..8
    cell.load();
    couple(cell, next, p, 9);
    cell.out(p);
    return cell.spec;
}

CircuitSpec drive_boost(const Drive& d) {
    Cell cell(d.boost.name);
    const Node g = couple(cell, d.boost.in, kInput, 3);  // 3, 4
    const Node p = common_cathode(cell, d.boost, g, 5);  // 5..7
    cell.load();
    couple(cell, d.third.in, p, 8);
    cell.out(p);
    return cell.spec;
}

CircuitSpec drive_third(const Drive& d) {
    Cell cell(d.third.name);
    const Node g = couple(cell, d.third.in, kInput, 3);  // 3, 4
    const Node p = common_cathode(cell, d.third, g, 5);  // 5..7
    const Node f = follower(cell, p, 8);                 // 8, 9
    cell.load();
    const Node o = tone_stack(cell, kDriveStack, f, 10);  // 10..15
    cell.add(resistor(o, kGround, assumed(kVolume)));  // the master pot's copy
    cell.out(f);
    return cell.spec;
}

constexpr double kCouplePower = 47e-9, kLeakPower = 220e3;

// Long-tailed pair (the driver valve of the amplifier: a 12AT7, nominal
// figures). Output 0 is the driven side's plate, output 1 the other's: the
// load has to rise with output 1 for the loop to be negative.
CircuitSpec inverter() {
    TriodeDevice at7;
    at7.mu = 60.0;
    at7.g = 3.7e-3;
    at7.k_mu = 60.0;
    at7.k_ex = 1.35;
    at7.k_kg1 = 460.0;
    at7.k_kp = 300.0;
    at7.k_kvb = 300.0;

    Cell cell("inverter");
    constexpr Node ga = 3, gb = 4, k = 5, j = 6, n = 7, b = 8, pa = 9, pb = 10;
    constexpr Node m = 11, q = 12, r = 13, xa = 14, xb = 15;
    cell.add(capacitor(kInput, ga, assumed(22e-9)));
    cell.add(resistor(ga, j, assumed(1e6)));
    cell.add(resistor(gb, j, assumed(1e6)));
    cell.add(capacitor(gb, n, assumed(100e-9)));
    cell.add(resistor(k, j, assumed(470)));
    cell.add(resistor(j, n, assumed(10e3)));
    cell.add(resistor(n, kGround, assumed(4.7e3)));
    cell.add(supply(b, assumed(390)));
    cell.add(resistor(b, pa, assumed(82e3)));
    cell.add(resistor(b, pb, assumed(100e3)));
    cell.add(capacitor(pa, pb, assumed(47e-12)));
    cell.valve(ga, pa, k, at7);
    cell.valve(gb, pb, k, at7);
    // Depth: in series with the feedback resistor, shorted by its capacitor
    // above the bass, so less is fed back there.
    cell.add(resistor(kFeedback, m, assumed(39e3)));
    cell.add(pot(m, m, n, assumed(1e6), knob(HeadKnob::Depth), PotTaper::Log));
    cell.add(capacitor(m, n, assumed(4.7e-9)));
    // Presence: shunts the tail's foot at the top, more as it is turned up.
    cell.add(capacitor(n, q, assumed(100e-9)));
    cell.add(resistor(q, r, assumed(470)));
    cell.add(pot(r, kGround, kGround, assumed(25e3), knob(HeadKnob::Presence), PotTaper::Linear));
    // The power stage's coupling network, copied.
    cell.load();
    cell.add(capacitor(pa, xa, assumed(kCouplePower)));
    cell.add(resistor(xa, kGround, assumed(kLeakPower)));
    cell.add(capacitor(pb, xb, assumed(kCouplePower)));
    cell.add(resistor(xb, kGround, assumed(kLeakPower)));
    cell.spec.output[0] = pa;
    cell.spec.output[1] = pb;
    cell.spec.outputs = 2;
    return cell.spec;
}

PowerStageSpec power_stage(bool half) {
    PowerStageSpec p;
    const dsp::PowerTube tube = dsp::tube_kt88();
    p.device = tube.device;
    p.device_origin = tube.origin;
    p.tubes_per_side = half ? 1 : 2;
    p.coupling_f = assumed(kCouplePower);
    p.grid_leak_ohms = assumed(kLeakPower);
    p.grid_stop_ohms = assumed(1.5e3);
    p.screen_ohms = assumed(1e3);
    p.grid_current_ohms = assumed(1e3);
    p.bias_v = assumed(-53);  // about 50 mA a valve, 23 W at its plate
    p.cathode_ohms = assumed(0);
    p.cathode_f = assumed(0);
    p.transformer.plate_to_plate_ohms = assumed(2200);
    p.transformer.primary_h = assumed(20);
    p.transformer.leakage_h = assumed(5e-3);
    p.transformer.winding_ohms = assumed(50);
    p.transformer.winding_f = assumed(1e-9);
    p.transformer.core_origin = Origin::Assumed;
    p.load.nominal_ohms = assumed(16);
    p.rail = {assumed(480), assumed(475), assumed(60), assumed(220e-6)};
    p.feedback_tap = assumed(0.5);
    return p;
}

}  // namespace

HeadSpec bulwark(const HeadSwitches& s) {
    HeadSpec h;
    const std::uint32_t channel = std::min<std::uint32_t>(s.channel, 2);
    if (channel == 0) {
        h.cell[h.cells++] = clean_input();
        h.cell[h.cells++] = recovery(kCleanStack, HeadKnob::Gain, true, HeadKnob::Master);
    } else {
        const Drive& d = channel == 1 ? kRhythm : kLead;
        const HeadKnob master = channel == 1 ? HeadKnob::Master2 : HeadKnob::Master3;
        h.cell[h.cells++] = drive_input(d);
        h.cell[h.cells++] = drive_second(d, s.boost ? d.boost.in : d.third.in);
        if (s.boost) h.cell[h.cells++] = drive_boost(d);
        h.cell[h.cells++] = drive_third(d);
        h.cell[h.cells++] = recovery(kDriveStack, master, false, master);
    }
    h.inverter = inverter();
    h.power = power_stage(s.half_power);
    return h;
}

}  // namespace sonora::native::amp
