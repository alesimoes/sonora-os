// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only while app/cmd_tonematch.cpp does not exist (ADR-0066 §5,
// ADR-0309): the subcommand is known, so the dispatch table is final, but
// it fails. The command line it will take is in tonematch_report.h.
#include <cstdio>

#include "commands.h"

namespace sonora::analyze::app {

int run_tonematch_command(const std::vector<std::string>&, const std::atomic<bool>&) {
    std::fputs("sonora-analyze: tonematch: not implemented\n", stderr);
    return 1;
}

}  // namespace sonora::analyze::app
