// SPDX-License-Identifier: GPL-3.0-or-later
#include "edge_declick.h"

#include <algorithm>
#include <cstddef>

namespace sonora {
namespace {

// Its two sides sum to one, so a crossfade between two copies of the same
// audio (a consolidated range beside the clip it was cut from) is unheard.
constexpr FadeCurve kShape = FadeCurve::SCurve;

int64_t source_end(const DeclickClip& c) { return c.source_offset + (c.end - c.start); }

bool continues(const DeclickClip& left, const DeclickClip& right) {
    return source_end(left) == right.source_offset &&
           left.region->channels == right.region->channels;
}

// False when neither file holds audio past the cut.
bool crossfade(DeclickClip& left, DeclickClip& right, int64_t most) {
    const int64_t before = std::min(most, right.source_offset);
    const int64_t after = std::min(most, left.source_frames - source_end(left));
    if (before <= 0 && after <= 0) return false;
    if (before >= after) {
        left.fade_out_start = left.end - before;
        right.start -= before;
        right.source_offset -= before;
        right.fade_in_end = left.end;
    } else {
        left.fade_out_start = left.end;
        left.end += after;
        right.fade_in_end = left.end;
    }
    left.fade_out_shape = kShape;
    right.fade_in_shape = kShape;
    return true;
}

void fade_in(DeclickClip& c, int64_t n) {
    if (c.source_offset == 0 && !c.recorded) return;
    c.fade_in_end = c.start + n;
    c.fade_in_shape = kShape;
}

void fade_out(DeclickClip& c, int64_t n) {
    if (source_end(c) >= c.source_frames && !c.recorded) return;
    c.fade_out_start = c.end - n;
    c.fade_out_shape = kShape;
}

}  // namespace

void declick_edges(std::vector<DeclickClip>& clips, int64_t frames) {
    if (frames <= 0) return;
    // As the operator left them: joining one pair moves edges that the next
    // pair must still see where they were.
    struct Edge {
        int64_t most;
        bool in;
        bool out;
        bool meets_next;
    };
    std::vector<Edge> edges;
    edges.reserve(clips.size());
    for (std::size_t i = 0; i < clips.size(); ++i) {
        const DeclickClip& c = clips[i];
        edges.push_back({std::min(frames, (c.end - c.start) / 2), c.fade_in_end == c.start,
                         c.fade_out_start == c.end,
                         i + 1 < clips.size() && c.end == clips[i + 1].start});
    }
    for (std::size_t i = 0; i < clips.size(); ++i) {
        const bool met = i > 0 && edges[i - 1].meets_next;
        if (!met && edges[i].in) fade_in(clips[i], edges[i].most);
        if (!edges[i].meets_next) {
            if (edges[i].out) fade_out(clips[i], edges[i].most);
            continue;
        }
        DeclickClip& left = clips[i];
        DeclickClip& right = clips[i + 1];
        const Edge& l = edges[i];
        const Edge& r = edges[i + 1];
        if (l.out && r.in) {
            if (continues(left, right)) continue;
            if (crossfade(left, right, std::min(l.most, r.most))) continue;
        }
        if (l.out) fade_out(left, l.most);
        if (r.in) fade_in(right, r.most);
    }
}

void set_declick_source(const model::Snapshot& snapshot, const model::Region& region,
                        DeclickClip& clip) {
    clip.region = &region;
    clip.source_frames = 0;
    clip.recorded = false;
    bool first = true;
    for (const model::SourceRef& ref : region.channels) {
        const model::Source* src = snapshot.sources->find(ref.source);
        if (src == nullptr) continue;
        clip.source_frames = first ? src->length : std::min<int64_t>(clip.source_frames, src->length);
        clip.recorded = clip.recorded || src->kind == model::SourceKind::Recorded;
        first = false;
    }
}

}  // namespace sonora
