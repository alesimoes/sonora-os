// SPDX-License-Identifier: GPL-3.0-or-later
//
// A target shape file for the Finisher's File slot, written to the temp
// folder: a steep tilt (+12 dB at 30 Hz to -12 dB at 16 kHz re pink), far
// from every profile, so steering to it is audible in a test's output.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fin_test {

inline std::string write_tilted_target(const char* tag) {
    const std::filesystem::path p = std::filesystem::temp_directory_path() /
                                    ("sonora_finisher_" + std::string(tag) + "_" + std::to_string(std::rand()) + ".json");
    std::ofstream(p) << "{\"bands_hz\": [30, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000],"
                        " \"db\": [12, 9.3, 6.6, 4, 1.3, -1.3, -4, -6.6, -9.3, -12]}\n";
    return p.string();
}

}  // namespace fin_test
