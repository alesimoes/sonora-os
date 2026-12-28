// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference side of ADR-0417: the same CircuitSpec the plug-in plays,
// written out for ngspice, so the two answers come from one parts list and two
// solvers. Used by the --spice-generate and --spice-check modes (spice.h) and
// never in CI, which compares with the committed reference.json.
//
// Devices are written as spice.h's netlists write them (the published laws as
// behavioural sources), never as a vendor's model file.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/dsp/circuit.h"
#include "sonora/dsp/power_stage.h"

namespace sonora::measure {

// Subcircuits only: the caller adds the source, the analysis and the title.
// Nodes: "in", "fb", the outputs "out0"...; everything else is internal and
// prefixed, so several cells join in one netlist. `controls`: 0 to 1, as
// CircuitCell::set_controls().

// A cell as it is played, with the copied load of the next stage in it.
std::string cell_subcircuit(const dsp::CircuitSpec& spec, const std::string& name, const double* controls,
                            std::uint32_t control_count);
// The chain joined plate to plate, the copied loads left out: what the cut
// into cells is measured against.
std::string chain_subcircuit(const dsp::CircuitSpec* cell, std::uint32_t cells, const std::string& name,
                             const double* controls, std::uint32_t control_count);
// Inverter plates in, load out; the core as a linear primary inductance.
std::string power_subcircuit(const dsp::PowerStageSpec& spec, const std::string& name);

}  // namespace sonora::measure
