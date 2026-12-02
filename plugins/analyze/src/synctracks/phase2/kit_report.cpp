// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_report.h"

#include <cmath>

namespace sonora::analyze::synctracks {

SyncKitFigures kit_report_figures(const KitPlan& plan) {
    const KitFigures& f = plan.figures;
    SyncKitFigures k;
    k.preset = f.preset.empty() ? "minimal" : f.preset;
    k.hits_moved = f.hits_moved;
    k.hits_total = f.hits_total;
    k.largest_shift_ms = f.largest_shift_ms;
    k.skipped_joins = f.skipped_joins;
    k.worst_join_level_db = f.worst_level_db;  // SyncKitFigures' names (sync_tracks_phase2.h, 18.8)
    k.worst_join_kink = f.worst_kink;
    return k;
}

phase2::KitPlanSummary kit_plan_summary(const KitPlan& plan) {
    const KitFigures& f = plan.figures;
    phase2::KitPlanSummary s;
    s.planned = true;
    s.preset = f.preset.empty() ? "minimal" : f.preset;
    s.hits_moved = f.hits_moved;
    s.hits_total = f.hits_total;
    s.largest_shift_ms = f.largest_shift_ms;
    s.skipped_joins = f.skipped_joins;
    s.worst_join_level_db = f.worst_level_db;
    s.worst_join_kink = f.worst_kink;
    return s;
}

void kit_report_runovers(const KitPlan& plan, double rate, std::vector<SyncRunOver>& runovers) {
    const double tol = 0.002 * rate;
    for (const KitRunOverOutcome& o : plan.runovers) {
        if (o.outcome != "fixed" && o.outcome != "too close") continue;
        for (SyncRunOver& r : runovers)
            if (std::fabs(double(r.frame) - o.frame) <= tol) r.outcome = o.outcome == "fixed" ? "fixed" : "too_close";
    }
}

void kit_report(const KitPlan& plan, double rate, SyncPhase2& block) {
    block.kit = kit_report_figures(plan);
    kit_report_runovers(plan, rate, block.runovers);
}

}  // namespace sonora::analyze::synctracks
