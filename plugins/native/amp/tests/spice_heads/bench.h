// SPDX-License-Identifier: GPL-3.0-or-later
//
// The test bench round spice_circuit.h's subcircuits, and the reading of what
// ngspice writes.
#pragma once

#include <string>
#include <vector>

#include "cases.h"

namespace sonora::native::suites::amp_heads {

// Every one a multiple of 10 Hz: the model's window of 0.1 s is coherent.
constexpr double kAcHz[] = {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000};
constexpr std::size_t kAcPoints = sizeof kAcHz / sizeof kAcHz[0];

std::string number(double v);
std::string title(const std::string& what);
std::string options();
// "ac" at each frequency, each output into a file of its own.
std::string ac_commands(const double* hz, std::size_t points, const std::vector<std::string>& outputs);
std::vector<std::string> ac_files(std::size_t points, std::size_t outputs);

// The values of a wrdata file written after "op": one a vector.
bool read_op(const std::string& path, std::size_t vectors, Numbers& out, std::string& error);
// Appends the level in dB of each of ac_files(), output by output.
bool read_ac(const std::string& work, std::size_t points, std::size_t outputs, Numbers& out, std::string& error);
// Never -inf: a reference is JSON.
double level_db(double magnitude);

}  // namespace sonora::native::suites::amp_heads
