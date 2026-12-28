// SPDX-License-Identifier: GPL-3.0-or-later
//
// `drum-kit analyze | audition | build`: kits cut out of a file (ADR-0400).
// `args[0]` is the verb. Exit codes of ADR-0046; 2 asks the caller to print
// the usage.
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace sonora::analyze::app {

int run_drum_kit_extract(const std::vector<std::string>& args, const std::atomic<bool>& cancel);

}  // namespace sonora::analyze::app
