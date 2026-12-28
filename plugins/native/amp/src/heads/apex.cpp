// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apex: three whole channels and one resonance. Note section 7, whose first
// paragraph says on what terms its values are used.
// Sourced: the preamp, inverter and feedback of the 50 W version, with the
// supply voltages its drawing prints. Assumed: the 100 W version's power
// section (tubes a side, supply, transformer), pot tapers, and where the note
// names a part but not where it sits (channels 1 and 2 above all, whose stage
// order is ours: 1 is V1A, V6B, follower; 2 is V1A, V5B, V5A, V6B, follower).
//
// Each network between two stages is a function, so the copy that loads a
// stage is the same list as the next stage's input (circuit_cell.h).
//
// What the inverter owes its power stage: output 0 is the plate of the triode
// the signal drives (side A), output 1 the other; the load's voltage returned
// at kFeedback must be in phase with the inverter's input, or the loop is not
// negative.
#include <algorithm>

#include "heads.h"

namespace sonora::native::amp {
namespace {

using dsp::assumed;
using dsp::capacitor;
using dsp::doubtful;
using dsp::Node;
using dsp::Part;
using dsp::PotTaper;
using dsp::resistor;
using dsp::sourced;
using dsp::supply;
using dsp::kFeedback;
using dsp::kGround;
using dsp::kInput;

// A cell being written down: parts appended, nodes handed out as asked.
struct Sheet {
    dsp::CircuitSpec spec;
    std::uint32_t parts = 0;
    Node free = dsp::kFirstFree;
    bool in_load = false;

    explicit Sheet(const char* name) { spec.name = name; }
    Node node() noexcept { return free++; }
    void add(const Part& p) noexcept {
        spec.part[parts++] = p;
        spec.load_parts += in_load;
    }
    // What is added from here on is the copy of the next network (load_parts).
    void begin_load() noexcept {
        in_load = true;
        spec.load_parts = 0;
    }
    void valve(Node g, Node p, Node k) noexcept { spec.triode[spec.triodes++] = {g, p, k, {}}; }
    Node rail(double volts) noexcept {
        const Node b = node();
        add(supply(b, sourced(volts)));
        return b;
    }
};

// The drawing's supply nodes: the preamp's two and the inverter's.
constexpr double kRailW = 270.0, kRailX = 315.0, kRailY = 420.0;

// One channel's knobs, as control numbers.
struct Bank {
    std::uint8_t gain, bass, middle, treble, presence, master;
};
Bank bank(std::uint32_t channel) noexcept {
    const auto of = [channel](HeadKnob first) { return at(channel_knob(first, channel)); };
    return {of(HeadKnob::Gain),   of(HeadKnob::Bass),     of(HeadKnob::Middle),
            of(HeadKnob::Treble), of(HeadKnob::Presence), of(HeadKnob::Master)};
}

// A common-cathode stage behind the grid `g`. ck 0: unbypassed. Returns the plate.
Node gain_stage(Sheet& s, Node g, double volts, dsp::Value rp, dsp::Value rk, double ck = 0.0) noexcept {
    const Node b = s.rail(volts), p = s.node(), k = s.node();
    s.add(resistor(b, p, rp));
    s.add(resistor(k, kGround, rk));
    if (ck > 0.0) s.add(capacitor(k, kGround, sourced(ck)));
    s.valve(g, p, k);
    return p;
}

// Coupling capacitor and grid leak, the plainest way to the next grid.
void couple(Sheet& s, Node from, Node g, dsp::Value c, dsp::Value leak) noexcept {
    s.add(capacitor(from, g, c));
    s.add(resistor(g, kGround, leak));
}

// ---- channel 3 ----

void input_network(Sheet& s, Node from, Node g) noexcept {
    s.add(resistor(from, g, assumed(68e3)));
    s.add(resistor(g, kGround, assumed(1e6)));
}
// The gain pot, its bright capacitor from the top to the wiper.
void gain3_network(Sheet& s, Node from, Node g, const Bank& k) noexcept {
    const Node top = s.node();
    s.add(capacitor(from, top, assumed(22e-9)));  // the drawing's value was not read
    s.add(dsp::pot(top, g, kGround, sourced(1e6), k.gain, PotTaper::Log));
    s.add(capacitor(top, g, sourced(1e-9)));
}
void to_v2a(Sheet& s, Node from, Node g) noexcept {
    const Node a = s.node();
    s.add(capacitor(from, a, sourced(1e-9)));
    s.add(resistor(a, g, sourced(470e3)));
    s.add(resistor(g, kGround, sourced(820e3)));
}
// Capacitor, shunt, series resistor: the shape of the next two.
void divided(Sheet& s, Node from, Node g, double shunt, double series) noexcept {
    const Node a = s.node();
    s.add(capacitor(from, a, sourced(22e-9)));
    s.add(resistor(a, kGround, sourced(shunt)));
    s.add(resistor(a, g, sourced(series)));
}
void to_v3b(Sheet& s, Node from, Node g) noexcept { divided(s, from, g, 330e3, 220e3); }
void to_v3a(Sheet& s, Node from, Node g) noexcept {
    const Node a = s.node();
    s.add(capacitor(from, a, sourced(22e-9)));
    s.add(resistor(a, g, sourced(1e6)));
    s.add(resistor(g, kGround, sourced(150e3)));
}
// The load V4B's grid network is on the stage before it: its own feedback
// holds the grid nearly still, so the series megohm ends at ground.
void v4b_load(Sheet& s, Node from) noexcept {
    const Node a = s.node();
    couple(s, from, a, sourced(22e-9), sourced(1e6));
}

// ---- channels 1 and 2 ----

void gain12_network(Sheet& s, Node from, Node g, const Bank& k) noexcept {
    const Node a = s.node(), h = s.node(), top = s.node(), w = s.node();
    s.add(capacitor(from, a, sourced(4.7e-9)));
    s.add(resistor(a, top, doubtful(330e3)));
    s.add(resistor(a, h, doubtful(220e3)));
    s.add(capacitor(h, top, doubtful(220e-12)));
    s.add(resistor(top, kGround, doubtful(27e3)));
    s.add(dsp::pot(top, w, kGround, sourced(250e3), k.gain, PotTaper::Log));
    couple(s, w, g, doubtful(4.7e-9), assumed(1e6));
}
void to_v5a(Sheet& s, Node from, Node g) noexcept { couple(s, from, g, sourced(4.7e-9), assumed(1e6)); }
void crunch_to_v6(Sheet& s, Node from, Node g) noexcept {
    const Node a = s.node();
    s.add(capacitor(from, a, sourced(3.3e-9)));
    s.add(resistor(a, g, sourced(390e3)));
    s.add(resistor(g, kGround, sourced(180e3)));
}

// ---- follower, stack and volume, all channels ----

// The follower's way into the stack: series resistor, and a shunt to ground.
Node follower_network(Sheet& s, Node from, double shunt) noexcept {
    const Node top = s.node(), h = s.node();
    s.add(resistor(from, top, sourced(43e3)));
    s.add(resistor(top, h, sourced(shunt)));
    s.add(capacitor(h, kGround, sourced(10e-9)));
    return top;
}

struct StackValues {
    double treble_pot, bass_pot, mid_pot, slope, c_treble, c_bass, c_mid, shunt;
};
constexpr StackValues kStacks[3] = {
    {250e3, 250e3, 25e3, 100e3, 250e-12, 100e-9, 22e-9, 43e3},
    {250e3, 250e3, 25e3, 47e3, 470e-12, 100e-9, 22e-9, 43e3},
    {250e3, 1e6, 25e3, 47e3, 470e-12, 22e-9, 22e-9, 33e3},
};

// Passive, from the follower's cathode to the volume's wiper. Its load, the
// inverter's bootstrapped input, is light enough to leave out.
dsp::CircuitSpec stack_cell(const StackValues& v, const Bank& k) noexcept {
    Sheet s("tone stack and volume");
    const Node in = follower_network(s, kInput, v.shunt);
    const Node top = s.node(), out = s.node(), bot = s.node(), x = s.node(), m = s.node(), w = s.node(),
               vol = s.node();
    s.add(capacitor(in, top, sourced(v.c_treble)));
    s.add(resistor(in, x, sourced(v.slope)));
    s.add(capacitor(x, bot, sourced(v.c_bass)));
    s.add(capacitor(x, w, sourced(v.c_mid)));
    s.add(dsp::pot(top, out, bot, sourced(v.treble_pot), k.treble, PotTaper::Linear));
    s.add(dsp::pot(bot, bot, m, sourced(v.bass_pot), k.bass, PotTaper::Log));
    s.add(dsp::pot(m, w, kGround, sourced(v.mid_pot), k.middle, PotTaper::Linear));
    s.add(dsp::pot(out, vol, kGround, assumed(1e6), k.master, PotTaper::Log));
    s.spec.output[0] = vol;
    return s.spec;
}

// V6B (or V4B's stage) and its follower, direct-coupled through a divider.
void follower_stage(Sheet& s, Node plate, double volts, double series, double upper, double lower,
                    double shunt) noexcept {
    const Node g = s.node(), dm = s.node(), b = s.rail(volts), k = s.node();
    s.add(resistor(plate, g, sourced(series)));
    s.add(resistor(g, dm, sourced(upper)));
    s.add(resistor(dm, kGround, sourced(lower)));
    s.add(capacitor(dm, kGround, sourced(220e-9)));
    s.add(resistor(k, kGround, sourced(100e3)));
    s.valve(g, b, k);
    s.begin_load();
    follower_network(s, k, shunt);
    s.spec.output[0] = k;
}

// ---- cells ----

using Network = void (*)(Sheet&, Node, Node);

// Network in, one stage, and the next network as its load.
template <class In, class Load>
dsp::CircuitSpec stage_cell(const char* name, In in, double volts, dsp::Value rp, dsp::Value rk, double ck,
                            Load load, double plate_cap = 0.0) noexcept {
    Sheet s(name);
    const Node g = s.node();
    in(s, kInput, g);
    const Node p = gain_stage(s, g, volts, rp, rk, ck);
    if (plate_cap > 0.0) s.add(capacitor(p, kGround, sourced(plate_cap)));
    s.begin_load();
    load(s, p);
    s.spec.output[0] = p;
    return s.spec;
}

// A load: the next network, ending at a grid with no valve.
auto copy_of(Network n) noexcept {
    return [n](Sheet& s, Node from) { n(s, from, s.node()); };
}

std::uint32_t lead_cells(dsp::CircuitSpec* cell, const Bank& k) noexcept {
    const auto gain = [&k](Sheet& s, Node from, Node g) { gain3_network(s, from, g, k); };
    cell[0] = stage_cell("V1B", input_network, kRailW, sourced(220e3), sourced(1.8e3), 1e-6,
                         [&gain](Sheet& s, Node p) {
                             const Node h = s.node();
                             s.add(resistor(p, h, doubtful(68e3)));
                             s.add(capacitor(h, kGround, doubtful(470e-12)));
                             s.begin_load();  // those two are the plate's own
                             gain(s, p, s.node());
                         });
    cell[1] = stage_cell("V2B", gain, kRailW, sourced(100e3), sourced(1.8e3), 1e-6, copy_of(to_v2a));
    Sheet v2a("V2A");
    const Node g = v2a.node();
    to_v2a(v2a, kInput, g);
    const Node b = v2a.rail(kRailW), p = v2a.node(), c = v2a.node();
    v2a.add(resistor(b, p, sourced(100e3)));
    v2a.add(capacitor(b, p, sourced(1e-9)));
    v2a.add(resistor(c, kGround, sourced(5.1e3)));
    v2a.valve(g, p, c);
    v2a.begin_load();
    to_v3b(v2a, p, v2a.node());
    v2a.spec.output[0] = p;
    cell[2] = v2a.spec;
    cell[3] = stage_cell("V3B", to_v3b, kRailX, sourced(220e3), sourced(1.8e3), 1e-6, copy_of(to_v3a));
    cell[4] = stage_cell("V3A", to_v3a, kRailX, sourced(220e3), sourced(2.2e3), 0.0, v4b_load);

    Sheet v4("V4B and follower");
    const Node a = v4.node(), g4 = v4.node(), h = v4.node();
    v4.add(capacitor(kInput, a, sourced(22e-9)));
    v4.add(resistor(a, g4, sourced(1e6)));
    v4.add(resistor(g4, kGround, sourced(1e6)));
    const Node p4 = gain_stage(v4, g4, kRailX, sourced(100e3), sourced(2.2e3));
    v4.add(capacitor(p4, h, sourced(22e-9)));
    v4.add(resistor(h, g4, sourced(1e6)));
    follower_stage(v4, p4, kRailX, 560e3, 220e3, 330e3, kStacks[2].shunt);
    cell[5] = v4.spec;
    cell[6] = stack_cell(kStacks[2], k);
    return 7;
}

// V6B, its follower and channel `ch`'s stack, behind the network `in`.
template <class In>
std::uint32_t last_cells(dsp::CircuitSpec* cell, std::uint32_t at_cell, In in, const Bank& k,
                         const StackValues& stack) noexcept {
    Sheet s("V6B and follower");
    const Node g = s.node();
    in(s, kInput, g);
    const Node p = gain_stage(s, g, kRailX, sourced(100e3), sourced(1.5e3), 22e-6);
    follower_stage(s, p, kRailX, 430e3, 150e3, 430e3, stack.shunt);
    cell[at_cell] = s.spec;
    cell[at_cell + 1] = stack_cell(stack, k);
    return at_cell + 2;
}

std::uint32_t clean_cells(dsp::CircuitSpec* cell, const Bank& k) noexcept {
    const auto gain = [&k](Sheet& s, Node from, Node g) { gain12_network(s, from, g, k); };
    cell[0] = stage_cell("V1A", input_network, kRailW, sourced(100e3), sourced(1.5e3), 1e-6,
                         [&gain](Sheet& s, Node p) { gain(s, p, s.node()); });
    return last_cells(cell, 1, gain, k, kStacks[0]);
}

std::uint32_t crunch_cells(dsp::CircuitSpec* cell, const Bank& k) noexcept {
    const auto gain = [&k](Sheet& s, Node from, Node g) { gain12_network(s, from, g, k); };
    cell[0] = stage_cell("V1A", input_network, kRailW, sourced(100e3), sourced(1.5e3), 1e-6,
                         [&gain](Sheet& s, Node p) { gain(s, p, s.node()); });
    cell[1] = stage_cell("V5B", gain, kRailW, sourced(100e3), sourced(1.5e3), 22e-6, copy_of(to_v5a));
    cell[2] = stage_cell("V5A", to_v5a, kRailW, sourced(100e3), sourced(1.5e3), 0.0, copy_of(crunch_to_v6),
                         270e-12);
    return last_cells(cell, 3, crunch_to_v6, k, kStacks[1]);
}

// ---- inverter and power ----

// Long-tailed pair with the feedback in its tail: resonance in the feedback
// resistor's path, presence across the tail's foot.
dsp::CircuitSpec inverter_cell(const Bank& k) noexcept {
    Sheet s("phase inverter");
    const Node g1 = s.node(), g2 = s.node(), c = s.node(), j = s.node(), f = s.node(), b = s.rail(kRailY),
               p1 = s.node(), p2 = s.node(), r = s.node(), w = s.node(), l1 = s.node(), l2 = s.node();
    s.add(capacitor(kInput, g1, sourced(22e-9)));
    s.add(resistor(g1, j, sourced(1e6)));
    s.add(capacitor(g2, f, doubtful(47e-9)));
    s.add(resistor(g2, j, sourced(1e6)));
    s.add(resistor(c, j, sourced(470)));
    s.add(resistor(j, f, sourced(10e3)));
    s.add(resistor(f, kGround, sourced(4.7e3)));
    s.add(resistor(b, p1, sourced(82e3)));
    s.add(resistor(b, p2, sourced(100e3)));
    s.add(capacitor(p1, p2, sourced(47e-12)));
    s.add(resistor(kFeedback, r, sourced(39e3)));
    s.add(dsp::pot(r, r, f, sourced(1e6), at(HeadKnob::Depth), PotTaper::Linear));
    s.add(capacitor(r, f, sourced(6.8e-9)));
    s.add(dsp::pot(f, w, kGround, sourced(10e3), k.presence, PotTaper::Linear));
    s.add(capacitor(w, kGround, sourced(136e-9)));  // two of 68n
    s.begin_load();
    s.add(capacitor(p1, l1, sourced(47e-9)));
    s.add(resistor(l1, kGround, sourced(220e3)));
    s.add(capacitor(p2, l2, sourced(47e-9)));
    s.add(resistor(l2, kGround, sourced(220e3)));
    s.valve(g1, p1, c);
    s.valve(g2, p2, c);
    s.spec.outputs = 2;
    s.spec.output[0] = p1;
    s.spec.output[1] = p2;
    return s.spec;
}

// The 100 W section: nothing of it was read, so nothing here is sourced. Two
// pairs of 6L6GC on fixed bias, about 30 mA a valve, at the supply voltages the
// 50 W version's drawing prints.
dsp::PowerStageSpec power_section() noexcept {
    dsp::PowerStageSpec p;
    const dsp::PowerTube tube = dsp::tube_6l6gc();
    p.device = tube.device;
    p.device_origin = tube.origin;
    p.tubes_per_side = 2;
    p.coupling_f = assumed(47e-9);
    p.grid_leak_ohms = assumed(220e3);
    p.grid_stop_ohms = assumed(1.5e3);
    p.screen_ohms = assumed(470);
    p.grid_current_ohms = assumed(1e3);
    p.bias_v = assumed(-56);
    p.transformer.plate_to_plate_ohms = assumed(3400);
    p.transformer.primary_h = assumed(20);
    p.transformer.leakage_h = assumed(10e-3);
    p.transformer.winding_ohms = assumed(80);
    p.transformer.winding_f = assumed(1e-9);
    p.load.nominal_ohms = assumed(16);
    p.rail = {assumed(485), assumed(480), assumed(100), assumed(220e-6)};
    p.feedback_tap = assumed(0.5);  // which tap the 39k hangs on is not known
    return p;
}

}  // namespace

HeadSpec apex(const HeadSwitches& sw) {
    const std::uint32_t channel = std::min(sw.channel, 2u);
    const Bank k = bank(channel);
    HeadSpec h;
    h.cells = channel == 0 ? clean_cells(h.cell, k) : channel == 1 ? crunch_cells(h.cell, k) : lead_cells(h.cell, k);
    h.inverter = inverter_cell(k);
    h.power = power_section();
    return h;
}

}  // namespace sonora::native::amp
