// SPDX-License-Identifier: GPL-3.0-or-later
//
// What is published about a head and can be held against its model, one file
// a head (ADR-0417 section 6). suite_heads.cpp runs every one the same way;
// the netlist references are made from the HeadSpec itself and need no entry.
#pragma once

#include <cstdint>

#include "../../src/heads/heads.h"

namespace sonora::native::suites::amp_heads {

// A voltage printed on the drawing: cell, node, volts, and how far the model
// may be, as a share (0.15 where the supply is printed too; looser needs its
// reason beside it).
struct PrintedVoltage {
    std::uint32_t cell;
    dsp::Node node;
    double volts, tolerance;
};
// A stated range of a control: from 0 to 10, everything else at noon, small
// signal, at `hz`.
struct StatedRange {
    amp::HeadKnob knob;
    double hz, db, tolerance_db;
};

struct HeadFacts {
    amp::HeadSwitches switches;  // the position the voltages are printed for
    const PrintedVoltage* voltages = nullptr;
    std::uint32_t voltage_count = 0;
    const StatedRange* ranges = nullptr;
    std::uint32_t range_count = 0;
    std::uint32_t channels = 1;  // of the panel's switch
    // Parts of the cells and the inverter that may be Origin::Assumed, in the
    // switch position that has the most; a cell's copied load (load_parts) is not
    // counted again. The suite counts them: a guess added later shows as a failure.
    std::uint32_t assumed_parts = 0;
};

HeadFacts razor_facts();
HeadFacts brass_facts();
HeadFacts crown_head_facts();
HeadFacts anvil_facts();
HeadFacts chime_facts();
HeadFacts bulwark_facts();
HeadFacts forge_facts();
HeadFacts ember_facts();
HeadFacts apex_facts();

}  // namespace sonora::native::suites::amp_heads
