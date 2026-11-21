// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only while app/cmd_tonematch_drum.cpp does not exist (ADR-0325):
// the subcommand is known, so the dispatch table is final, but it fails.
// The command line it will take is in tonematch_drum.h.
#include <cstdio>

#include "commands.h"

namespace sonora::analyze::app {

int run_tonematch_drum_command(const std::vector<std::string>&, const std::atomic<bool>&) {
    std::fputs("sonora-analyze: tonematch-drum: not implemented\n", stderr);
    return 1;
}

}  // namespace sonora::analyze::app
