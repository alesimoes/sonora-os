// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where Mix Balance's target comes from (ADR-0315 §3): the genre table file
// (read through the contract's strict loader, which refuses a non-allowed
// licence and a table without `flat`) or the operator's reference mix, whose
// long-term spectrum, band dynamics and crest are measured exactly as the
// mix's own, so the comparison is like for like (ADR-0072: the reference is
// read and closed, only the measures are kept).
#pragma once

#include <string>

#include "sonora/analyze/mix_balance_target.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::mixbalance {

bool load_mix_targets_file(const std::string& path, MixTargetTable& out, std::string& error);

// `reference` is a mono mix at the analysis rate. Fails when its spectrum or
// dynamics cannot be measured (too short, silent): the target would be a guess.
bool reference_target(const MonoBuffer& reference, const std::string& name, MixTarget& out, std::string& error);

}  // namespace sonora::analyze::mixbalance
