// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the heads' checks (suite_heads.cpp) and their SPICE references
// (cases.h) share: the facts table, the switch positions that are different
// circuits, and small renders through the engine.
#pragma once

#include <vector>

#include "../../src/heads/head_engine.h"
#include "../heads/head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts facts_of(std::uint32_t head);  // by the index in amp::kHeads

// Everything a circuit says, as numbers: two switch positions that give the
// same ones are one circuit.
std::vector<double> signature(const dsp::CircuitSpec& c);
std::vector<double> signature(const dsp::PowerStageSpec& p);
std::vector<double> signature(const amp::HeadSpec& h);

// Every position of the front's switches, one per different circuit.
struct Position {
    amp::HeadSwitches switches;
    amp::HeadSpec spec;
};
std::vector<Position> positions(std::uint32_t head, std::uint32_t channels,
                                const amp::HeadEntry* table = amp::kHeads);

// The knobs, by HeadKnob's number, a cascade head (no parts list) answers to.
std::vector<std::uint32_t> heard_knobs(const amp::HeadSpec& spec);

// Renders through the engine at these knobs, from rest.
void play(amp::HeadEngine& e, const amp::HeadKnobs& k, std::vector<float>& l, std::vector<float>& r);
// The fundamental's level, in dB, of a sine too small to clip, at 48 kHz.
double small_signal_db(amp::HeadEngine& e, const amp::HeadKnobs& k, double hz);
// The same sine's peak at the loudspeaker's terminals, in volts.
double small_signal_volts(amp::HeadEngine& e, const amp::HeadKnobs& k, double hz);

}  // namespace sonora::native::suites::amp_heads
