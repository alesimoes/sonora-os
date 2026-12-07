// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_plan.h"

#include <algorithm>
#include <cmath>

#include "synctracks/phase2/kit_check.h"
#include "synctracks/phase2/kit_gesture.h"
#include "synctracks/phase2/kit_pieces.h"
#include "synctracks/phase2/kit_rules.h"

namespace sonora::analyze::synctracks {

namespace {

double to_ms(double frames, double rate) { return 1000.0 * frames / rate; }

void runover_outcomes(const KitInput& in, const KitSettings& s, KitPlan& plan) {
    plan.runovers.clear();
    plan.figures.runovers_resolved = plan.figures.runovers_too_close = 0;
    for (const KitRunOver& r : in.runovers) {
        if (r.first >= in.hits.size() || r.second >= in.hits.size()) continue;
        const KitHit& a = in.hits[r.first];
        const KitHit& b = in.hits[r.second];
        KitRunOverOutcome o;
        o.runover = r;
        o.frame = b.at;
        o.interval_ms = to_ms(b.at - a.at, s.rate);
        o.grid_ms = to_ms(b.grid - a.grid, s.rate);
        o.after_ms = to_ms(b.at + double(plan.shift[r.second]) - a.at - double(plan.shift[r.first]), s.rate);
        if (plan.why[r.first] == KitWhy::too_close || plan.why[r.second] == KitWhy::too_close) {
            o.outcome = "too close";
            ++plan.figures.runovers_too_close;
        } else if (plan.shift[r.first] != 0 || plan.shift[r.second] != 0) {
            o.outcome = "fixed";
            ++plan.figures.runovers_resolved;
        } else {
            o.outcome = "not moved";
        }
        plan.runovers.push_back(o);
    }
}

void shift_figures(const KitInput& in, const KitSettings& s, KitPlan& plan) {
    KitFigures& f = plan.figures;
    f.preset = kit_preset_name(s.preset);
    f.hits_total = int(in.hits.size());
    f.hits_moved = 0;
    f.largest_shift_ms = f.median_shift_ms = 0.0;
    std::vector<double> moved;
    for (std::size_t i = 0; i < plan.shift.size(); ++i)
        if (kit_counts_move(in, plan, i)) moved.push_back(std::fabs(to_ms(double(plan.shift[i]), s.rate)));
    f.hits_moved = int(moved.size());
    if (moved.empty()) return;
    std::sort(moved.begin(), moved.end());
    f.largest_shift_ms = moved.back();
    const std::size_t m = moved.size() / 2;
    f.median_shift_ms = moved.size() % 2 ? moved[m] : 0.5 * (moved[m - 1] + moved[m]);
}

}  // namespace

KitPlan plan_kit_shifts(const KitInput& in, const KitSettings& s) {
    KitPlan plan;
    kit_errors(in, s, plan);
    kit_rule_shifts(in, s, plan);
    kit_gesture_follow(in, plan);
    plan.figures.dropped_by_check = 0;
    do plan.figures.dropped_by_check += kit_check_plan(in, s, plan);
    while (kit_gesture_settle(in, plan));
    plan.pieces = kit_pieces(in, plan);
    runover_outcomes(in, s, plan);
    shift_figures(in, s, plan);
    return plan;
}

KitPlan plan_kit(const Members& members, const KitInput& in, const KitSettings& s) {
    KitPlan plan = plan_kit_shifts(in, s);
    if (members.empty()) return plan;
    kit_plan_joins(members, in, s, plan);
    // A dropped join can undo a run-over's fix: the outcomes and figures are
    // those of the plan that will be applied.
    runover_outcomes(in, s, plan);
    shift_figures(in, s, plan);
    return plan;
}

std::vector<Target> kit_moved_targets(const std::vector<Onset>& onsets, const KitPlan& plan) {
    std::vector<Target> t;
    for (const Onset& o : onsets)
        if (!o.foreign && !o.beating) t.push_back({o.peak + double(shift_at(plan.pieces, o.peak)), o.strength});
    std::stable_sort(t.begin(), t.end(), [](const Target& a, const Target& b) { return a.at < b.at; });
    return t;
}

}  // namespace sonora::analyze::synctracks
