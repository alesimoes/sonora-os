// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2 join planner (design 18.5): a move whose join fails is
// dropped, and the planner ends with a plan it can apply. On the owner's
// live kit the hits' heads were out of time order, the failed piece's drop
// found no hit, and the planner ran out its guard: 630 skipped joins, 271
// hits reported moved, none applied (2026-12-02). No audio: an empty mic
// list fails every join, which is the case to end cleanly.
#include <cstdio>

#include "sync_kit.h"
#include "synctracks/phase2/kit_pieces.h"

using namespace sync_kit;

namespace {

void heads_out_of_order() {
    std::printf("every failed join drops its own hits, heads in any order\n");
    KitInput in = backbeat(std::vector<double>(kBeats, 0.0), 8.0);
    KitPlan plan;
    plan.shift.assign(in.hits.size(), 0);
    plan.error.assign(in.hits.size(), 0.0);
    plan.why.assign(in.hits.size(), KitWhy::kept);
    // Four moved hits, each its own piece; the third's head peaks before
    // the second's (a run whose mics peak apart).
    for (std::size_t i = 1; i <= 4; ++i) plan.shift[i] = std::int64_t(100 * i), plan.why[i] = KitWhy::preset;
    in.onsets[in.hits[2].onset].peak = in.onsets[in.hits[1].onset].peak - frames(5.0);
    const std::vector<Piece> p = kit_pieces(in, plan);
    CHECK(p.size() == 6);
    for (std::size_t k = 0; k + 1 < p.size(); ++k) CHECK(p[k].m_hi == p[k + 1].m_lo);
    if (p.size() == 6) CHECK(p[2].m_lo == 2 && p[2].m_hi == 3 && p.back().m_hi == in.hits.size());

    kit_plan_joins(Members{}, in, settings(KitPreset::tight), plan);
    int moved = 0;
    for (std::int64_t d : plan.shift) moved += d != 0;
    std::printf("    moved %d, skipped %d, pieces %zu, joins %zu\n", moved, plan.figures.skipped_joins, plan.pieces.size(),
                plan.joins.size());
    CHECK(moved == 0);
    CHECK(plan.figures.skipped_joins == 4);
    CHECK(plan.pieces.size() == plan.joins.size() + 1);
}

}  // namespace

int main() {
    heads_out_of_order();
    return finish("analyze_synctracks_kit_joins");
}
