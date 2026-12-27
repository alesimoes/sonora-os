// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_elastic/timing_proposals.h"

#include <algorithm>
#include <cstdlib>

namespace sonora::ui {

namespace {

// The index of the reference nearest `hit`, the earlier of two as near.
std::size_t nearest(const std::vector<std::int64_t>& reference, std::int64_t hit) {
    const auto after = std::lower_bound(reference.begin(), reference.end(), hit);
    const auto i = static_cast<std::size_t>(after - reference.begin());
    if (i == 0) return 0;
    if (i == reference.size()) return i - 1;
    return hit - reference[i - 1] <= reference[i] - hit ? i - 1 : i;
}

}  // namespace

TimingProposals propose_moves(const std::vector<std::int64_t>& hits,
                              const std::vector<std::int64_t>& reference, std::int64_t length,
                              const FollowSettings& settings) {
    TimingProposals out;
    out.length = length;
    // Per reference hit, the distance of the closest of ours: any other on
    // the same one is the doubled hit.
    std::vector<std::int64_t> closest(reference.size(), INT64_MAX);
    std::vector<std::size_t> owner(reference.size(), 0);
    std::vector<std::size_t> match(hits.size(), 0);
    for (std::size_t i = 0; i < hits.size() && !reference.empty(); ++i) {
        match[i] = nearest(reference, hits[i]);
        const std::int64_t away = std::llabs(reference[match[i]] - hits[i]);
        if (away >= closest[match[i]]) continue;
        closest[match[i]] = away;
        owner[match[i]] = i;
    }
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const std::int64_t hit = hits[i];
        if (hit <= 0 || hit >= length) continue;  // the clip's edges never move
        if (reference.empty()) {
            out.alone.push_back(hit);
            continue;
        }
        const std::int64_t distance = reference[match[i]] - hit;
        const std::int64_t away = std::llabs(distance);
        const std::int64_t to = hit + distance * settings.strength / 100;
        if (away <= settings.tolerance) {
            out.kept.push_back(hit);
        } else if (away > settings.reach || to <= 0 || to >= length || to == hit) {
            out.alone.push_back(hit);
        } else {
            const bool doubled = owner[match[i]] != i;
            out.moves.push_back({hit, to, !doubled, doubled});
        }
    }
    return out;
}

bool warp_markers_of(const TimingProposals& p, std::vector<api::WarpMarker>& out, std::string& why) {
    out.clear();
    const bool any = std::any_of(p.moves.begin(), p.moves.end(),
                                 [](const TimingMove& m) { return m.accepted; });
    if (!any) {
        why = "no move is ticked, so nothing would change";
        return false;
    }
    std::vector<api::WarpMarker> all;
    for (const TimingMove& m : p.moves) all.push_back({m.from, m.accepted ? m.to : m.from});
    for (const std::int64_t at : p.kept) all.push_back({at, at});
    for (const std::int64_t at : p.alone) all.push_back({at, at});
    all.push_back({p.length, p.length});
    std::sort(all.begin(), all.end(), [](const api::WarpMarker& a, const api::WarpMarker& b) {
        return a.source < b.source;
    });
    if (all.size() > api::kMaxElasticMarkers) {
        why = "the clip has more than " + std::to_string(api::kMaxElasticMarkers - 1) +
              " hits; separate it and follow one part at a time";
        return false;
    }
    std::int64_t last = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i].target <= last) {
            why = "hit " + std::to_string(i + 1) + " of the clip would land on or before the one "
                  "ahead of it; untick one of the two";
            return false;
        }
        last = all[i].target;
    }
    out = std::move(all);
    return true;
}

}  // namespace sonora::ui
