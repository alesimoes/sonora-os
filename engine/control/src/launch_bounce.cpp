// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/launch_bounce.h"

#include <algorithm>

namespace sonora {

namespace {

struct OpenSpan {
    std::shared_ptr<const ClipSource> source;
    std::int64_t start = 0;
};

// Cuts one span and keeps each pass's source beside it.
void close_span(std::uint32_t track, const OpenSpan& span, std::int64_t stop, std::int64_t from,
                std::int64_t to, std::vector<BouncePass>& out) {
    std::vector<PlacedPass> passes;
    place_span(track, span.source->clip, span.start, stop, from, to, passes);
    for (const PlacedPass& p : passes) out.push_back(BouncePass{p, span.source});
}

const model::Playlist* active_playlist(const model::TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
}

}  // namespace

std::uint64_t events_lost_in(const std::vector<LostEvents>& holes, std::int64_t from,
                             std::int64_t to) {
    std::uint64_t lost = 0;
    for (const LostEvents& h : holes) {
        // (after, before] meets [from, to).
        if (h.after < to - 1 && h.before >= from) lost += h.count;
    }
    return lost;
}

std::vector<BouncePass> bounce_passes(const std::vector<LoggedEvent>& log, std::uint32_t tracks,
                                      std::int64_t from, std::int64_t to) {
    std::vector<BouncePass> out;
    std::vector<OpenSpan> open(tracks);
    for (const LoggedEvent& e : log) {
        const std::uint32_t t = e.event.track;
        if (t >= tracks) continue;
        OpenSpan& span = open[t];
        if (span.source != nullptr) {
            close_span(t, span, e.event.frame, from, to, out);
            span.source = nullptr;
        }
        if (e.event.kind == launch::Transition::Kind::Start && e.source != nullptr) {
            span = OpenSpan{e.source, e.event.frame};
        }
    }
    // Still playing when the bounce was asked for: the span runs to the
    // window's end.
    for (std::uint32_t t = 0; t < tracks; ++t) {
        if (open[t].source != nullptr) close_span(t, open[t], to, from, to, out);
    }
    return out;
}

BouncePlan plan_bounce(const model::Snapshot& document, const std::vector<BouncePass>& passes,
                       std::size_t members_per_compound) {
    BouncePlan plan;
    const std::size_t per = std::clamp<std::size_t>(members_per_compound, 1,
                                                    model::kMaxCompoundMembers);
    const auto& tracks = document.edit->tracks;
    model::Id next = document.next_id;
    // A span's passes arrive together, in loop order: the track's next pass
    // continues its span when it has the same source and a higher loop
    // index; a re-trigger starts again at 0.
    struct Last {
        const ClipSource* source = nullptr;
        std::uint16_t loop = 0;
    };
    std::vector<Last> last(tracks.size());
    std::vector<model::PlaceRegion> places;
    std::vector<std::size_t> group_of;   // per place: its span's index in spans
    // The group a span's passes join is named after its first region.
    struct Span {
        model::Id id = 0;
        bool repeats = false;
    };
    std::vector<Span> spans;
    std::vector<std::size_t> current(tracks.size(), SIZE_MAX);
    for (const BouncePass& b : passes) {
        const PlacedPass& p = b.pass;
        if (p.track >= tracks.size() || tracks[p.track]->kind != model::TrackKind::Audio) {
            ++plan.skipped;
            continue;
        }
        const model::TrackEdit& t = *tracks[p.track];
        const model::Playlist* active = active_playlist(t);
        if (active == nullptr) {
            ++plan.skipped;
            continue;
        }
        model::PlaceRegion op;
        op.playlist = active->id;
        op.region.id = next++;
        op.split_right_id = next++;
        op.region.name = b.source->name;
        op.region.position = p.position;
        op.region.length = p.length;
        op.region.source_offset = p.source_offset;
        op.region.channels = b.source->channels;
        op.region.gain_db = b.source->clip.gain_db;
        op.region.loop = p.loop;

        Last& l = last[p.track];
        const bool same_span = current[p.track] != SIZE_MAX && l.source == b.source.get() &&
                               p.loop > l.loop;
        if (!same_span) {
            current[p.track] = spans.size();
            spans.push_back(Span{op.region.id, false});
            l.source = b.source.get();
        }
        l.loop = p.loop;
        Span& span = spans[current[p.track]];
        if (same_span || p.loop > 0) span.repeats = true;
        group_of.push_back(current[p.track]);
        places.push_back(std::move(op));
    }
    // A repeat must belong to a group (model validation), and a lone pass
    // with no repeat stays a plain region as the operator would make it.
    for (std::size_t i = 0; i < places.size(); ++i) {
        const Span& span = spans[group_of[i]];
        if (span.repeats) places[i].region.clip_group = span.id;
    }
    for (std::size_t i = 0; i < places.size(); ++i) {
        if (i % per == 0) {
            plan.compounds.emplace_back();
            plan.compounds.back().label = kBounceLabel;
        }
        plan.compounds.back().ops.emplace_back(std::move(places[i]));
    }
    plan.regions = static_cast<std::uint32_t>(places.size());
    return plan;
}

}  // namespace sonora
