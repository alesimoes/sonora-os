// SPDX-License-Identifier: GPL-3.0-or-later
#include "sync_pieces.h"

#include <algorithm>
#include <limits>

namespace sonora::ui_sync_tracks::detail {

namespace {

constexpr model::Frames kMin = std::numeric_limits<model::Frames>::min() / 4;
constexpr model::Frames kMax = std::numeric_limits<model::Frames>::max() / 4;

}  // namespace

std::vector<Piece> cut_region(const model::Region& r, std::size_t origin, const UnitCuts& u, bool& clamped) {
    std::vector<Piece> parts;
    const std::size_t k = u.offsets.size();
    for (std::size_t s = 0; s < k; ++s) {
        // A shift that would put audio before frame 0 keeps its offset and
        // loses the head instead (owner, lvl2): reducing the offset, as
        // before, moved the whole piece off the beat it was planned for.
        const std::int64_t d = u.offsets[s];
        const model::Frames w0 = s == 0 ? kMin : u.joins[s - 1].at;
        const model::Frames w1 = s + 1 == k ? kMax : u.joins[s].at;
        const model::Frames want_lo = std::max(r.position + d, w0);
        const model::Frames lo = std::max<model::Frames>(want_lo, 0);
        if (lo != want_lo) clamped = true;
        const model::Frames hi = std::min(r.end() + d, w1);
        if (hi > lo) {
            parts.push_back({lo, hi, d, s, origin, 0, false});
            parts.back().reach = r.end() + d;
        }
    }
    // Edge fragments keep the neighbour's offset; a short middle part (only
    // when two joins are close) goes to the part before it.
    while (parts.size() > 1) {
        std::size_t i = parts.size();
        for (std::size_t j = 0; j < parts.size(); ++j)
            if (parts[j].hi - parts[j].lo < u.min_piece) {
                i = j;
                break;
            }
        if (i == parts.size()) break;
        if (i == 0) {
            parts[1].lo = std::max<model::Frames>(r.position + parts[1].offset, 0);
        } else if (i + 1 == parts.size()) {
            parts[i - 1].hi = r.end() + parts[i - 1].offset;
        } else {
            parts[i - 1].hi = parts[i].hi;
        }
        parts.erase(parts.begin() + std::ptrdiff_t(i));
    }
    for (std::size_t i = 0; i < parts.size(); ++i) parts[i].part = i;
    // A last part cut at a join that ends the region on another region's
    // start ends in a fade-out, not a hard cut (design 8.2).
    if (!parts.empty() && parts.back().hi < r.end() + parts.back().offset) parts.back().trimmed = true;
    return parts;
}

std::size_t count_overlaps(const std::vector<model::Region>& regions) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < regions.size(); ++i) {
        if (regions[i].position < 0 || regions[i].length <= 0) ++n;
        if (i + 1 < regions.size() && regions[i].end() > regions[i + 1].position) ++n;
    }
    return n;
}

bool settle(std::vector<Piece>& pieces) {
    std::stable_sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.lo < b.lo; });
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        if (i + 1 < pieces.size() && pieces[i].hi > pieces[i + 1].lo) {
            pieces[i].hi = pieces[i + 1].lo;
            pieces[i].trimmed = true;
        }
        if (pieces[i].hi <= pieces[i].lo) return false;
    }
    // A later part pushed forward leaves a gap after its neighbour; the source
    // between them would be played nowhere. The earlier part runs on over it
    // (its own tail, as far as its source reaches), so no audio is dropped and
    // the join can be crossfaded like any other (measured on the owner's
    // session: 50-90 ms of real signal lost per join).
    for (std::size_t i = 0; i + 1 < pieces.size(); ++i) {
        Piece& a = pieces[i];
        const Piece& b = pieces[i + 1];
        // Any later stretch of the same region: a short middle part merged
        // into its neighbour leaves the stretch numbers non-consecutive.
        if (a.origin != b.origin || b.stretch <= a.stretch || a.hi >= b.lo) continue;
        a.hi = std::min(b.lo, a.reach);
        if (a.hi < b.lo) continue;
        a.trimmed = true;
    }
    return true;
}

model::Region piece_region(const model::Region& r, const Piece& p, model::Frames min_fade) {
    model::Region out = r;
    out.position = p.lo;
    out.length = p.hi - p.lo;
    out.source_offset = r.source_offset + (p.lo - p.offset - r.position);
    if (p.lo != r.position + p.offset) out.fade_in = model::Fade{};
    if (p.trimmed) out.fade_out.length = std::max(out.fade_out.length, min_fade);
    else if (p.hi != r.end() + p.offset) out.fade_out = model::Fade{};
    // Clipped to the part; the two fades never overlap.
    out.fade_in.length = std::min(out.fade_in.length, out.length / 2);
    out.fade_out.length = std::min(out.fade_out.length, out.length - out.fade_in.length);
    return out;
}

}  // namespace sonora::ui_sync_tracks::detail
