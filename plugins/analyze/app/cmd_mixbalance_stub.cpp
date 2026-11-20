// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only while app/cmd_mixbalance.cpp does not exist (ADR-0066 §5,
// ADR-0315): the subcommand is known, so the dispatch table is final, but
// it fails. The command line it will take is in mix_balance_report.h.
#include <cstdio>

#include "commands.h"

namespace sonora::analyze::app {

int run_mixbalance_command(const std::vector<std::string>&, const std::atomic<bool>&) {
    std::fputs("sonora-analyze: mixbalance: not implemented\n", stderr);
    return 1;
}

}  // namespace sonora::analyze::app
