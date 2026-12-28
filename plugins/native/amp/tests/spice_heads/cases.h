// SPDX-License-Identifier: GPL-3.0-or-later
//
// The SPICE references of the heads (ADR-0417 section 6). One list of cases a
// head, read by two programs: the generator (generate.cpp) runs each netlist
// in ngspice and commits it with its answer under tests/spice/<head>/; the
// check (check.cpp) writes the netlist again, compares it with the committed
// one byte for byte, and holds the model against the answer. ngspice never
// runs in CI.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "support.h"

namespace sonora::native::suites::amp_heads {

// The tolerances of ADR-0417 section 6.
constexpr double kOpShare = 0.01;
// Below this a share of a voltage means nothing: a grid resting at 0 V.
constexpr double kOpFloorV = 1e-3;
constexpr double kCellDb = 0.2, kCellEcoDb = 0.5;
constexpr double kStackDb = 0.1;
constexpr double kPreampDb = 0.5;
constexpr double kHarmonicDb = 0.5, kHarmonicFloorDbc = -60.0;
constexpr double kTravelDb = 0.5;

using Numbers = std::vector<double>;
using Results = std::map<std::string, Numbers>;  // by case name

struct Report {
    int checks = 0, failures = 0;
    // Passes when value <= bar; prints only what fails.
    void check(const std::string& what, double value, double bar);
    void fail(const std::string& what);
};

struct Case {
    std::string name;
    // Empty: an earlier case it takes a voltage from has no answer.
    std::function<std::string(const Results&)> netlist;
    std::vector<std::string> files;  // what ngspice writes
    std::function<bool(const std::string& work, Numbers& out, std::string& error)> read;
    std::function<void(const Numbers& ref, Report& r, const std::string& what)> compare;
};

// The cases of one head, in an order in which each one's inputs come first.
struct HeadCases {
    std::vector<Case> cases;
    std::vector<std::string> broken;  // what could not be made a case
    // Cell case names by the circuits up to that cell, and each position's
    // inverter case.
    std::map<std::vector<double>, std::string> cell_name;
};
HeadCases head_cases(std::uint32_t head);
// The amplifier's cases (amp_cases.cpp), after the cells'.
void add_amp_cases(std::uint32_t head, HeadCases& out);

std::string head_dir(std::uint32_t head);  // "crown head" -> "crown_head"
// The key of HeadCases::cell_name: cells 0 to `last`, the inverter being cells.
std::vector<double> prefix_key(const amp::HeadSpec& h, std::uint32_t last);
const dsp::CircuitSpec& cell_of(const amp::HeadSpec& h, std::uint32_t i);

}  // namespace sonora::native::suites::amp_heads
