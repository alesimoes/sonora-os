// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built only while app/cmd_guitar_layer.cpp does not exist (ADR-0066 §5,
// ADR-0381): the subcommand is known, so the dispatch table is final.
#include <cstdio>

#include "commands.h"

namespace sonora::analyze::app {

int run_guitar_layer_command(const std::vector<std::string>&, const std::atomic<bool>&) {
    std::fputs("sonora-analyze: guitar-layer: not implemented\n", stderr);
    return 1;
}

}  // namespace sonora::analyze::app
