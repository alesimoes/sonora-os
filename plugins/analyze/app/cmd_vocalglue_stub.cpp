// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only while app/cmd_vocalglue.cpp does not exist (ADR-0066 §5,
// ADR-0312/0313): the subcommand is known, so the dispatch table is final,
// but it fails. The command lines it will take are in vocal_glue_report.h.
#include <cstdio>

#include "commands.h"

namespace sonora::analyze::app {

int run_vocalglue_command(const std::vector<std::string>&, const std::atomic<bool>&) {
    std::fputs("sonora-analyze: vocalglue: not implemented\n", stderr);
    return 1;
}

}  // namespace sonora::analyze::app
