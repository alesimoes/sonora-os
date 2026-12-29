// SPDX-License-Identifier: GPL-3.0-or-later
//
// The contract between a head and the engine that plays it (ADR-0417).
//
// A head is a function from its switches to a parts list, in a file of its
// own (razor.cpp, brass.cpp...): no state and no code on the audio thread. It
// is called from prepare(). head_engine.h plays any HeadSpec. A curve, a
// filter or a shelf that stands for a circuit is not a head: if this cannot
// say something a drawing has, that is an amendment to ask of the architect.
//
//   guitar --> cell 0 --> ... --> cell n-1 --> inverter --> power stage --> load
//                                                 ^                          |
//                                                 +---- kFeedback -----------+
//
// Every cell's output 0 is the next one's kInput. The inverter has two
// outputs, its plates, and takes the feedback tap's voltage at kFeedback:
// presence, resonance and focus are parts of the inverter's cell, between
// kFeedback and its tail. A head without a loop leaves kFeedback out.
//
// Rules for a head's file:
// - each value is sourced(), doubtful() or assumed(); a sourced one stands on
//   a row of brain/research/2026-12-27-classic-heads-circuit-values.md, whose
//   section the file names. No maker's or model's name in the file.
// - a control of the panel is a pot of the circuit: control = at(HeadKnob::x).
// - a switch changes parts, in the function, from HeadSwitches.
// - of power.load only nominal_ohms, the output tap's, is the head's. The
//   speaker is the rig's: loaded_head() (head_rig.h) fills in the rest.
// - cells are cut as circuit_cell.h says; the inverter carries a copy of the
//   power stage's coupling capacitors and grid leaks as its load.
//
// The input stage of any of them, for the shape of it:
//
//   using namespace dsp;
//   constexpr Node g = 3, p = 4, k = 5, b = 6;
//   h.cell[0] = {"input stage",
//                {resistor(kInput, g, sourced(68e3)), resistor(g, kGround, sourced(1e6)),
//                 supply(b, assumed(300)), resistor(b, p, sourced(100e3)),
//                 resistor(k, kGround, sourced(2.7e3)), capacitor(k, kGround, sourced(0.68e-6)),
//                 /* last, the copy of the next cell's network, from p: 5 parts */},
//                5, 1, {{g, p, k, {}}}, 1, {p}};
#pragma once

#include <array>
#include <cstdint>

#include "cascade.h"
#include "sonora/dsp/circuit.h"
#include "sonora/dsp/power_stage.h"
#include "sonora/dsp/power_tubes.h"

namespace sonora::native::amp {

// The front panel's switches, read in prepare(). A head ignores what it has not.
struct HeadSwitches {
    std::uint32_t channel = 1;    // 0, 1, 2; past the head's last: its last
    bool crunch = true;           // Razor, channel 1
    bool cascade = true;          // Brass: one channel into the other
    bool boost = false;           // Bulwark, Forge: a gain stage more
    bool notch = false;           // Forge, channel 2
    bool modern = true;           // Anvil: the feedback loop open
    bool tube_rectifier = false;  // Anvil
    bool pentodes = false;        // Anvil: its other power tubes
    bool half_power = false;      // Bulwark, Ember
};

// The knobs a head may use as pots. AmpImpl fills HeadKnobs in this order
// (voice_render.cpp); a head prints its own words on the panel (ADR-0417,
// the table of section 4).
enum class HeadKnob : std::uint8_t {
    Gain, Bass, Middle, Treble, Presence, Master,
    Gain2, Bass2, Middle2, Treble2, Presence2, Master2,
    Gain3, Bass3, Middle3, Treble3, Presence3, Master3,
    Depth, Cut,
    Bright,  // a switch that may move while playing: 0 or 1, ramped. Write it as
             // a variable resistor of 10M in series with its capacitor.
    Count,
};
constexpr std::uint32_t kHeadKnobCount = static_cast<std::uint32_t>(HeadKnob::Count);
static_assert(kHeadKnobCount <= 32, "dsp::CircuitCell::kMaxControls");
constexpr std::uint8_t at(HeadKnob k) noexcept { return static_cast<std::uint8_t>(k); }
// The knob of a bank for a channel: channel_knob(HeadKnob::Bass, 2) is Bass3.
constexpr HeadKnob channel_knob(HeadKnob first, std::uint32_t channel) noexcept {
    return static_cast<HeadKnob>(static_cast<std::uint32_t>(first) + 6 * (channel < 2 ? channel : 2));
}

struct HeadKnobs {
    std::array<double, kHeadKnobCount> pos;  // 0 to 1
    double sag = 30.0;                       // percent; 30 is the circuit's own supply
    double tight_hz = 20.0;
    double gate_db = -80.0;                  // VoiceInput::kGateOffDb
    HeadKnobs() {
        pos.fill(0.5);
        pos[static_cast<std::uint32_t>(HeadKnob::Bright)] = 0.0;
    }
};

constexpr std::uint32_t kMaxHeadCells = 8;

struct HeadSpec {
    std::uint32_t cells = 0;  // 0: this head is not written yet, and is refused
    dsp::CircuitSpec cell[kMaxHeadCells] = {};
    dsp::CircuitSpec inverter;
    dsp::PowerStageSpec power;
    // A head played by cascade_amp.h instead: no cells; of `power`, the load.
    CascadeSpec cascade;
    bool empty() const noexcept { return cells == 0 && cascade.voicing == nullptr; }
};

}  // namespace sonora::native::amp
