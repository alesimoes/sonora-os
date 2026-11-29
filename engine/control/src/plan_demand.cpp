// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plan_demand.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace sonora {

namespace {

uint64_t chunks_for(uint16_t channels, int64_t overlap, uint32_t chunk) {
    return static_cast<uint64_t>(channels) *
           (static_cast<uint64_t>((overlap + chunk - 1) / chunk) + 1);
}

// One track's segments as the sweep reads them, and where the window is in
// them. Every cursor only moves forward as the window does, because along
// a track neither starts nor ends decrease.
struct TrackSweep {
    std::vector<int64_t> start, end;
    std::vector<uint16_t> channels;
    // whole[i]: the chunks of segments [0, i) each lying whole in a window.
    std::vector<uint64_t> whole;
    std::size_t ends_after = 0;     // first segment that ends after p
    std::size_t starts_in = 0;      // first that starts at or after p
    std::size_t ends_past = 0;      // first that ends after p + w
    std::size_t starts_past = 0;    // first that starts at or after p + w
    // The track's demand at the last position asked, which holds for every
    // position before `until`: most positions are another track's edges.
    uint64_t value = 0;
    int64_t until = std::numeric_limits<int64_t>::min();

    TrackSweep(const std::vector<PlanSegment>& segs, uint32_t chunk) {
        const std::size_t n = segs.size();
        start.reserve(n);
        end.reserve(n);
        channels.reserve(n);
        whole.reserve(n + 1);
        whole.push_back(0);
        for (const PlanSegment& s : segs) {
            start.push_back(s.start);
            end.push_back(s.end);
            channels.push_back(s.channels);
            whole.push_back(whole.back() + chunks_for(s.channels, s.end - s.start, chunk));
        }
    }

    // A segment an edge of the window cuts. Its chunk count steps as the
    // window slides: `until` is brought back to the next step.
    uint64_t cut(std::size_t i, int64_t p, int64_t w, uint32_t chunk) {
        const int64_t c = chunk;
        const bool by_start = start[i] < p;
        const bool by_end = end[i] > p + w;
        const int64_t overlap = std::min(p + w, end[i]) - std::max(p, start[i]);
        if (by_start && !by_end) {
            // Shrinks a frame per frame: one chunk fewer once it is a
            // multiple of the chunk.
            until = std::min(until, p + (overlap - 1) % c + 1);
        } else if (by_end && !by_start) {
            // Grows a frame per frame: one more once it passes a multiple.
            until = std::min(until, p + (overlap + c - 1) / c * c - overlap + 1);
        }
        // Cut by both it covers the window whole until a cursor moves.
        return chunks_for(channels[i], overlap, chunk);
    }

    // `p` never less than the one before. `w` at least 1, so a segment that
    // ends after p and starts before p + w overlaps the window.
    void move_to(int64_t p, int64_t w, uint32_t chunk) {
        const std::size_t n = start.size();
        while (ends_after < n && end[ends_after] <= p) ++ends_after;
        while (starts_in < n && start[starts_in] < p) ++starts_in;
        while (ends_past < n && end[ends_past] <= p + w) ++ends_past;
        while (starts_past < n && start[starts_past] < p + w) ++starts_past;
        // The first position each cursor moves at.
        until = std::numeric_limits<int64_t>::max();
        if (ends_after < n) until = std::min(until, end[ends_after]);
        if (starts_in < n) until = std::min(until, start[starts_in] + 1);
        if (ends_past < n) until = std::min(until, end[ends_past] - w);
        if (starts_past < n) until = std::min(until, start[starts_past] - w + 1);
        value = 0;
        if (starts_in < ends_past) {
            // [starts_in, ends_past) lie whole in the window; those before
            // are cut by its start, those after by its end.
            value = whole[ends_past] - whole[starts_in];
            for (std::size_t i = ends_after; i < starts_in; ++i) value += cut(i, p, w, chunk);
            for (std::size_t i = ends_past; i < starts_past; ++i) value += cut(i, p, w, chunk);
        } else {
            for (std::size_t i = ends_after; i < starts_past; ++i) value += cut(i, p, w, chunk);
        }
    }
};

}  // namespace

uint64_t chunk_demand_at(const std::vector<std::vector<PlanSegment>>& tracks, int64_t p,
                         int64_t window, uint32_t chunk) {
    uint64_t total = 0;
    for (const auto& segs : tracks) {
        auto it = std::partition_point(segs.begin(), segs.end(),
                                       [p](const PlanSegment& s) { return s.end <= p; });
        for (; it != segs.end() && it->start < p + window; ++it) {
            const int64_t overlap = std::min(p + window, it->end) - std::max(p, it->start);
            if (overlap <= 0) continue;
            total += chunks_for(it->channels, overlap, chunk);
        }
    }
    return total;
}

uint64_t peak_chunk_demand(const std::vector<std::vector<PlanSegment>>& tracks, int64_t window,
                           uint32_t chunk) {
    // No window overlaps anything.
    if (window <= 0) return 0;
    std::vector<int64_t> positions{0};
    std::vector<TrackSweep> sweeps;
    for (const auto& segs : tracks) {
        if (segs.empty()) continue;
        sweeps.emplace_back(segs, chunk);
        for (const PlanSegment& s : segs) {
            for (const int64_t p : {s.start, s.start - window + 1, s.end - window, s.end - 1}) {
                if (p >= 0) positions.push_back(p);
            }
        }
    }
    // Tracks cut together share their edges: each position is asked once.
    std::sort(positions.begin(), positions.end());
    positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
    uint64_t peak = 0;
    uint64_t total = 0;
    for (const int64_t p : positions) {
        for (TrackSweep& t : sweeps) {
            if (p < t.until) continue;
            total -= t.value;
            t.move_to(p, window, chunk);
            total += t.value;
        }
        peak = std::max(peak, total);
    }
    return peak;
}

}  // namespace sonora
