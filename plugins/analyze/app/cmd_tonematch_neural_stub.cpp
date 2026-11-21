// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only while app/cmd_tonematch_neural.cpp does not exist (ADR-0323):
// the subcommand is known, so the dispatch table is final, but it fails.
// The command line it will take is in tonematch_neural.h.
#include <cstdio>

#include "commands.h"

namespace sonora::analyze::app {

int run_tonematch_neural_command(const std::vector<std::string>&, const std::atomic<bool>&) {
    std::fputs("sonora-analyze: tonematch-neural: not implemented\n", stderr);
    return 1;
}

}  // namespace sonora::analyze::app
