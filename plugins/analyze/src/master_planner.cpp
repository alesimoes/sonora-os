// SPDX-License-Identifier: GPL-3.0-or-later
//
// Placeholder of the contract slice (ADR-0318): refuses honestly, so a
// caller wired against the declaration gets an error, never an empty plan
// that would look like "nothing to do". PR-B (S5) replaces this file.
#include "sonora/analyze/master_planner.h"

namespace sonora::analyze {

bool MasterAssistantPlanner::propose(const model::Snapshot&, model::Plan&, std::string& error) {
    error = "master: planner not implemented";
    return false;
}

}  // namespace sonora::analyze
