// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only while app/cmd_master.cpp does not exist (ADR-0066 §5,
// ADR-0318): the subcommand is known, so the dispatch table is final, but
// it fails. The command line it will take:
//   sonora-analyze master <mix.wav> [--target-lufs N] [--ceiling N]
//       [--curve sonora|<ref.wav>] [--region S:E] [--quick] [--out r.json]
#include <cstdio>

#include "commands.h"

namespace sonora::analyze::app {

int run_master_command(const std::vector<std::string>&, const std::atomic<bool>&) {
    std::fputs("sonora-analyze: master: not implemented\n", stderr);
    return 1;
}

}  // namespace sonora::analyze::app
