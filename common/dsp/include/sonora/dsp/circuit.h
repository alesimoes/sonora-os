// SPDX-License-Identifier: GPL-3.0-or-later
//
// A small valve circuit written down as its parts list (ADR-0417 section 2):
// what a drawing says, as data. Two readers take the same table: CircuitCell
// (circuit_cell.h), which plays it, and the reference generator
// (plugins/native/measure, spice_circuit.h), which writes it out as an
// ngspice netlist. So the model and its reference cannot be two circuits, and
// the numbers come from two solvers.
//
// Every value carries where it came from. That is not a comment: the tests
// count the assumed ones, and the help page must not claim more than they allow.
#pragma once

#include <cstdint>

#include "sonora/dsp/triode.h"

namespace sonora::dsp {

enum class Origin : std::uint8_t {
    Assumed,   // our choice: no source found
    Doubtful,  // read, but the print is poor or two readings fit
    Sourced,   // read on the drawing, manual or data sheet the note cites
};
struct Value {
    double v = 0.0;
    Origin origin = Origin::Assumed;
};
constexpr Value sourced(double v) noexcept { return {v, Origin::Sourced}; }
constexpr Value doubtful(double v) noexcept { return {v, Origin::Doubtful}; }
constexpr Value assumed(double v) noexcept { return {v, Origin::Assumed}; }

using Node = std::uint8_t;
constexpr Node kGround = 0;
constexpr Node kInput = 1;     // an ideal source: what drives the cell
constexpr Node kFeedback = 2;  // a second ideal source; at 0 V where unused
constexpr Node kFirstFree = 3;
constexpr std::uint32_t kMaxNodes = 20;
constexpr std::uint32_t kMaxParts = 48;
constexpr std::uint32_t kMaxTriodes = 2;
constexpr std::uint32_t kMaxOutputs = 2;

enum class PartKind : std::uint8_t {
    End,        // the list stops here
    Resistor,   // a, b; ohms
    Capacitor,  // a, b; farads
    Supply,     // holds node a at `value` volts
    Pot,        // a the end the wiper reaches at 10, b the end at 0, w the wiper; ohms
};
enum class PotTaper : std::uint8_t { Linear, Log, ReverseLog };
constexpr std::uint8_t kNoControl = 0xFF;

struct Part {
    PartKind kind = PartKind::End;
    Node a = 0, b = 0, w = 0;
    Value value;
    // A pot: which of the controls given to set_controls() turns it.
    std::uint8_t control = kNoControl;
    PotTaper taper = PotTaper::Linear;
};

constexpr Part resistor(Node a, Node b, Value ohms) noexcept {
    return {PartKind::Resistor, a, b, 0, ohms, kNoControl, PotTaper::Linear};
}
constexpr Part capacitor(Node a, Node b, Value farads) noexcept {
    return {PartKind::Capacitor, a, b, 0, farads, kNoControl, PotTaper::Linear};
}
constexpr Part supply(Node a, Value volts) noexcept {
    return {PartKind::Supply, a, 0, 0, volts, kNoControl, PotTaper::Linear};
}
// A variable resistor is a pot whose wiper is tied to one end (w == a or b).
constexpr Part pot(Node a, Node w, Node b, Value ohms, std::uint8_t control, PotTaper taper) noexcept {
    return {PartKind::Pot, a, b, w, ohms, control, taper};
}

struct TriodeAt {
    Node grid = 0, plate = 0, cathode = 0;
    TriodeDevice device;
};

struct CircuitSpec {
    const char* name = "";  // "input stage": reference files and failures say it
    Part part[kMaxParts] = {};
    // How many parts at the end of the list are the copy of the next cell's
    // network (circuit_cell.h). The uncut reference leaves them out.
    std::uint32_t load_parts = 0;
    std::uint32_t triodes = 0;
    TriodeAt triode[kMaxTriodes] = {};
    std::uint32_t outputs = 1;
    Node output[kMaxOutputs] = {};
};

}  // namespace sonora::dsp
