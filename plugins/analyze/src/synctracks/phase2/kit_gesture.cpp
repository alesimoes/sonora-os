// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0353 "Kit gestures" rules 1, 3, 4, 5 and 7: grouping, the anchor, and
// what the planner and the followers read from them.
#include "synctracks/phase2/kit_gesture.h"

#include <algorithm>

#include "synctracks/phase2/kit_plan.h"

namespace sonora::analyze::synctracks {

namespace {

bool drum_taken(const KitInput& in, const std::vector<std::size_t>& have, const std::vector<std::size_t>& more) {
    for (std::size_t a : have)
        for (std::size_t b : more)
            if (in.hits[a].role == in.hits[b].role) return true;
    return false;
}

void set_gesture(KitPlan& plan, const KitGesture& g, std::int64_t shift, KitWhy why) {
    for (std::size_t h : g.hits) plan.shift[h] = shift, plan.why[h] = why;
}

bool moves(const KitPlan& plan, const KitGesture& g) {
    return std::any_of(g.hits.begin(), g.hits.end(), [&](std::size_t h) { return plan.shift[h] != 0; });
}

}  // namespace

std::size_t kit_anchor(const KitInput& in, const std::vector<std::size_t>& hits) {
    std::size_t best = kNoHit;
    for (std::size_t h : hits) {
        if (in.hits[h].ghost) continue;
        if (best == kNoHit || (in.hits[h].role == KitRole::kick && in.hits[best].role != KitRole::kick)) best = h;
    }
    return best;
}

std::vector<KitGesture> kit_gestures(const KitInput& in, double rate) {
    std::vector<std::vector<std::size_t>> at(in.onsets.size());
    for (std::size_t h = 0; h < in.hits.size(); ++h)
        if (in.hits[h].onset < at.size()) at[in.hits[h].onset].push_back(h);
    std::vector<KitGesture> out;
    const double window = kGestureSeconds * rate;
    for (std::size_t i = 0; i < in.onsets.size();) {
        KitGesture g;
        g.first = i;
        g.hits = at[i];
        std::size_t j = i + 1;
        for (; j < in.onsets.size() && in.onsets[j].peak - in.onsets[i].peak <= window; ++j) {
            if (drum_taken(in, g.hits, at[j])) break;
            g.hits.insert(g.hits.end(), at[j].begin(), at[j].end());
        }
        g.last = j - 1;
        i = j;
        if (g.hits.empty()) continue;
        g.anchor = kit_anchor(in, g.hits);
        out.push_back(std::move(g));
    }
    return out;
}

const KitGesture* kit_gesture_at(const KitInput& in, std::size_t onset) {
    auto it = std::upper_bound(in.gestures.begin(), in.gestures.end(), onset,
                               [](std::size_t o, const KitGesture& g) { return o < g.first; });
    if (it == in.gestures.begin()) return nullptr;
    --it;
    return onset <= it->last ? &*it : nullptr;
}

bool kit_same_gesture(const KitInput& in, std::size_t hit_a, std::size_t hit_b) {
    const KitGesture* a = kit_gesture_at(in, in.hits[hit_a].onset);
    return a != nullptr && a == kit_gesture_at(in, in.hits[hit_b].onset);
}

void kit_gesture_follow(const KitInput& in, KitPlan& plan) {
    for (const KitGesture& g : in.gestures) {
        if (g.hits.size() < 2) continue;
        std::int64_t d = g.anchor == kNoHit ? 0 : plan.shift[g.anchor];
        KitWhy why = g.anchor == kNoHit ? KitWhy::kept : plan.why[g.anchor];
        // A member of a run-over too close to separate pins the stroke.
        for (std::size_t h : g.hits)
            if (plan.why[h] == KitWhy::too_close) d = 0, why = KitWhy::too_close;
        set_gesture(plan, g, d, why);
    }
}

bool kit_gesture_settle(const KitInput& in, KitPlan& plan) {
    bool changed = false;
    for (const KitGesture& g : in.gestures) {
        if (g.hits.size() < 2 || !moves(plan, g)) continue;
        for (std::size_t h : g.hits) {
            const KitWhy w = plan.why[h];
            if (plan.shift[h] != 0 || (w != KitWhy::dropped && w != KitWhy::no_join)) continue;
            set_gesture(plan, g, 0, w);
            changed = true;
            break;
        }
    }
    return changed;
}

std::size_t kit_cut_onset(const KitInput& in, std::size_t hit) {
    const std::size_t o = in.hits[hit].onset;
    const KitGesture* g = kit_gesture_at(in, o);
    return g ? g->first : o;
}

Onset kit_join_onset(const KitInput& in, std::size_t onset) {
    Onset o = in.onsets[onset];
    if (const KitGesture* g = kit_gesture_at(in, onset))
        for (std::size_t i = g->first; i <= g->last; ++i) o.start = std::min(o.start, in.onsets[i].start);
    return o;
}

bool kit_counts_move(const KitInput& in, const KitPlan& plan, std::size_t hit) {
    if (plan.shift[hit] == 0) return false;
    const KitGesture* g = hit < in.hits.size() ? kit_gesture_at(in, in.hits[hit].onset) : nullptr;
    return !g || g->hits.front() == hit;
}

std::vector<Target> kit_gesture_targets(const KitInput& in, const KitPlan& plan) {
    if (in.gestures.empty()) return kit_moved_targets(in.onsets, plan);
    std::vector<Onset> heard;
    for (std::size_t i = 0; i < in.onsets.size(); ++i) {
        const KitGesture* g = kit_gesture_at(in, i);
        if (!g || g->anchor == kNoHit || !moves(plan, *g)) {
            // A hidden attack of a still gesture is no target: the followers
            // keep what they did with the pooled onsets (D14).
            if (i >= in.hidden.size() || !in.hidden[i]) heard.push_back(in.onsets[i]);
            continue;
        }
        if (i != in.hits[g->anchor].onset) continue;
        Onset a = in.onsets[i];
        for (std::size_t k = g->first; k <= g->last; ++k) a.strength = std::max(a.strength, in.onsets[k].strength);
        heard.push_back(a);
    }
    return kit_moved_targets(heard, plan);
}

}  // namespace sonora::analyze::synctracks
