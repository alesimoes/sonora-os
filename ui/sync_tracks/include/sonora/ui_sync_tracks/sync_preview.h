// SPDX-License-Identifier: GPL-3.0-or-later
//
// The preview the operator reads before Apply (ADR-0353 Decision 6): one
// row per track with its unit, what will happen to it and why, the number
// of cuts the plan makes, the median and largest offset, the worst join,
// and each piece's offset in ms. Pure, so it is tested without Qt.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/ui_sync_tracks/sync_plan.h"

namespace sonora::ui_sync_tracks {

struct PreviewRow {
    std::string track;
    std::string unit;
    std::string status;      // "Reference", "Moves", "Left alone: ..."
    bool moves = false;
    double confidence = 0.0;
    std::size_t cuts = 0;
    double median_ms = 0.0;
    double max_ms = 0.0;
    double worst_join_db = 0.0;
    std::vector<double> piece_ms;  // the offset of each stretch, in order
};

struct PreviewSummary {
    std::string tempo;   // "Measured 121.4 bpm (confidence 0.82); session 120"
    std::string key;     // "Key: A minor (0.71)" or empty
    std::string totals;  // "6 tracks move, 412 cuts; 2 left alone"
    bool tempo_differs = false;  // more than 0.5 bpm from the session's
};

// `plan` may be null (no plan could be built); cuts are then 0.
// `track_name` names a track id for the rows.
std::vector<PreviewRow> preview_rows(const analyze::SyncReport& r, const SyncPlan* plan,
                                     const std::function<std::string(std::uint64_t)>& track_name);

PreviewSummary preview_summary(const analyze::SyncReport& r, const std::vector<PreviewRow>& rows);

}  // namespace sonora::ui_sync_tracks
