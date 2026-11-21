// SPDX-License-Identifier: GPL-3.0-or-later
//
// The warm start of a tone search (ADR-0310 §2): a predicted starting chain
// and a per-parameter initial step, carried by `SearchRequest::warm_start`.
// It lives in its own header so `tone_search.h` gains one include and one
// optional field, and no searcher signature changes: drum and vocal
// searchers that never read the field keep compiling and behave as before.
//
// Unset (`std::nullopt`) means exactly today's search: the static seed and
// the searcher's default sigma. `--warm-start off` and every fallback leave
// it unset, which is what makes "off" bit-identical to the search without
// the hook.
// Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"

namespace sonora::analyze {

struct WarmStart {
    // The predicted starting chain; replaces `SearchRequest::seed`.
    ChainProposal seed;
    // Per searchable parameter, in `InstrumentProfile::params` order, in
    // normalised [0, 1] units: the model's uncertainty, used as the
    // initial CMA-ES sigma. Empty = the searcher's default sigma.
    std::vector<double> step_scale;
    // The manifest id of the model that made it (ADR-0066), for the report.
    std::string model_id;
};

}  // namespace sonora::analyze
