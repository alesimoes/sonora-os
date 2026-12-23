// SPDX-License-Identifier: GPL-3.0-or-later
//
// Who each strip of the state block is, for latency.report (api/latency_report.h):
// the block publishes indices only, so the report pairs each index with the
// id, name and per-slot plug-in names of the document's strip at the same
// position, as mixer.read names them (trk:12, bus:3, master).
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/api/latency_report.h"
#include "sonora/model/model.h"

namespace sonora {

// Tracks in display order, then the buses, then the Master.
std::vector<api::LatencyStripIdentity> latency_identities(const model::Snapshot& doc);

// The report's JSON from one frame of `block`. False with `why` when there is
// no block or its frame is stale (nothing published, or the read failed):
// zeros then say nothing about the plan.
bool build_latency_report(const void* block, std::size_t bytes, uint32_t sample_rate,
                          const std::vector<api::LatencyStripIdentity>& who, std::string& json,
                          std::string& why);

}  // namespace sonora
