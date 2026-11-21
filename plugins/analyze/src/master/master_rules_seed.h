// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second first guess of the Master Assistant's search: ADR-0046's rule
// table (data/mastering_rules.json) run on the whole mix, its console
// settings put into the chain (ADR-0318 §8, plan "Method (a)": rules kept as
// seed). The rule pass judges octave bands and moves the console's shelves,
// bells, compressor, saturation and width; the analytic seed (master_space.h)
// judges third-octave bands and adds eq cuts, a multiband and an imager.
// The searcher evaluates both and starts from the one that costs less.
// Offline only; allocates.
#pragma once

#include <string>

#include "master_space.h"
#include "sonora/analyze/mastering_rules.h"

namespace sonora::analyze::master {

// `analytic` supplies what the table has no word on (the level move split
// between the console and the eq output, the ceiling, the fixed values): the
// eq, multiband and imager start neutral, the console takes the table's values.
// False, with `error`, when the rule pass cannot read the mix (silent, too
// short): the search then has only the analytic seed.
bool build_rules_seed(const StereoBuffer& song, const MasteringRules& rules, const ChainProposal& analytic,
                      const LoudnessTarget& target, ChainProposal& out, std::string& error);

// The same, from a suggestion already made (a test's).
ChainProposal rules_seed_from(const MasteringSuggestion& suggestion, const ChainProposal& analytic);

}  // namespace sonora::analyze::master
