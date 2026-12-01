// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_sync_tracks/sync_preview.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sonora::ui_sync_tracks {

namespace {

std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[128];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

}  // namespace

std::vector<PreviewRow> preview_rows(const analyze::SyncReport& r, const SyncPlan* plan,
                                     const std::function<std::string(std::uint64_t)>& track_name) {
    std::vector<PreviewRow> rows;
    for (const auto& u : r.units) {
        double med = 0.0, mx = 0.0;
        analyze::sync_unit_offsets_ms(u, r.sample_rate, med, mx);
        double worst = 0.0;
        for (const auto& j : u.joins) worst = std::max(worst, j.level_db);
        for (auto id : u.track_ids) {
            PreviewRow row;
            row.track = track_name ? track_name(id) : std::to_string(id);
            row.unit = u.name;
            row.confidence = u.confidence;
            row.moves = u.applied;
            row.status = u.reference && !u.applied ? "Reference" : u.applied ? "Moves" : "Left alone: " + u.reason;
            if (u.applied) {
                row.median_ms = med;
                row.max_ms = mx;
                row.worst_join_db = worst;
                for (const auto& s : u.segments) row.piece_ms.push_back(1000.0 * double(s.offset) / double(r.sample_rate));
            }
            if (plan)
                for (const auto& t : plan->tracks)
                    if (t.track == id) row.cuts = t.cuts;
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

PreviewSummary preview_summary(const analyze::SyncReport& r, const std::vector<PreviewRow>& rows) {
    PreviewSummary s;
    if (r.tempo_found) {
        s.tempo = fmt("Measured %.1f bpm (confidence %.2f)", r.bpm, r.bpm_confidence) + fmt("; session %.1f bpm", r.session_bpm);
        s.tempo_differs = std::fabs(r.bpm - r.session_bpm) > 0.5;
    } else {
        s.tempo = "No tempo found" + fmt("; session %.1f bpm", r.session_bpm);
    }
    if (!r.key.empty()) s.key = "Key: " + r.key + fmt(" (%.2f)", r.key_confidence);
    std::size_t moving = 0, cuts = 0, alone = 0;
    for (const auto& row : rows) {
        if (row.moves) ++moving, cuts += row.cuts;
        else if (row.status != "Reference") ++alone;
    }
    s.totals = std::to_string(moving) + (moving == 1 ? " track moves, " : " tracks move, ") + std::to_string(cuts) +
               (cuts == 1 ? " cut" : " cuts") + "; " + std::to_string(alone) + " left alone";
    return s;
}

}  // namespace sonora::ui_sync_tracks
