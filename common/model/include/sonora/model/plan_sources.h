// SPDX-License-Identifier: GPL-3.0-or-later
//
// A rendered source inside a Mix Assistant apply (ADR-0307 amendment of
// 2026-12-15, ADR-0379 §6). The pool is outside undo (ADR-0009), so an
// AddSource is only taken back when the same Compound places it: undo then
// removes the region and the source stays a reference of the history
// (ADR-0358), as the pitch render's Compound does (ADR-0143 §1).
#pragma once

#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::model {

// Empty, or why `ops` may not carry its AddSources: each must be new to
// `at`'s pool, have a path relative under "Audio Files/" with no "..", and
// be named by a PlaceRegion later in `ops`. The file itself is checked by
// the caller, which knows the session folder.
std::string plan_sources_problem(const Snapshot& at, const std::vector<Member>& ops);

}  // namespace sonora::model
