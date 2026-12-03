// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_sync_tracks/sync_plan.h"

#include <algorithm>
#include <map>

#include "sonora/model/op_codec.h"
#include "sonora/model/playlist_regions.h"
#include "sync_pieces.h"

namespace sonora::ui_sync_tracks {

using detail::Piece;
using detail::UnitCuts;

namespace {

model::FadeShape to_fade_shape(analyze::SyncFade f) {
    switch (f) {
    case analyze::SyncFade::linear: return model::FadeShape::Linear;
    case analyze::SyncFade::equal_power: return model::FadeShape::EqualPower;
    case analyze::SyncFade::s_curve: return model::FadeShape::SCurve;
    }
    return model::FadeShape::SCurve;
}

const model::TrackEdit* find_track(const model::Snapshot& s, model::Id id) {
    if (!s.edit) return nullptr;
    for (const auto& t : s.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

const model::Playlist* active(const model::TrackEdit& t) {
    for (const auto& p : t.playlists)
        if (p->id == t.active_playlist) return p.get();
    return nullptr;
}

std::uint64_t mix(std::uint64_t h, std::uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h;
}

// The crossfade at a join, placed wholly before the cut (Align::Pre) so the
// earlier piece ends at the cut and its body never sums with the later
// piece's attack (owner, lvl2: the "encavaladinhas" after Align drums). At
// least `floor` (5 ms), more when the report asks; 0 when the floor does not
// fit. It draws on the right part's source before its start, the same handle
// the model checks (crossfade_problem) and the Fades dialog offers: limiting
// it to the parent region's span left every piece cut at its region's start
// a bare butt join with a source jump (measured on the owner's drums: clicks
// up to -0.5 dBFS on the kicks).
model::Frames fit_crossfade(model::Frames want, model::Frames floor, const model::Region& left,
                            const model::Region& right) {
    const model::Frames head = std::max<model::Frames>(right.source_offset, 0);
    const model::Frames x = std::min({std::max(want, floor), head, left.length / 2, right.length / 2});
    return x >= floor ? x : 0;
}

// Last resort at a join with no handle for a crossfade: the left piece fades
// out and the right one fades in, each at least `floor`, so the source jump
// is never a bare step. Clipped as piece_region clips, the fades never
// overlap inside one piece.
void fade_both_sides(model::Region& left, model::Region& right, model::Frames floor) {
    left.fade_out.length = std::max(left.fade_out.length, floor);
    left.fade_out.length = std::min(left.fade_out.length, left.length - left.fade_in.length);
    right.fade_in.length = std::max(right.fade_in.length, floor);
    right.fade_in.length = std::min(right.fade_in.length, right.length / 2);
    right.fade_out.length = std::min(right.fade_out.length, right.length - right.fade_in.length);
}

bool has_operator_crossfade(const model::Playlist& pl, const model::Region& a, const model::Region& b) {
    if (a.end() != b.position) return false;
    for (const auto& x : pl.crossfades)
        if (x.left == a.id && x.right == b.id) return true;
    return false;
}

// Design 8.2: two regions joined by the operator's crossfade are one span
// and share one shift across it, so the crossfade stays where it was on
// both. The right region's first part takes the left's last shift; the
// change moves to the right region's next join.
void share_shift_across_crossfades(const model::Playlist& pl, std::vector<std::vector<Piece>>& per_region) {
    for (std::size_t i = 0; i + 1 < per_region.size(); ++i) {
        auto& left = per_region[i];
        auto& right = per_region[i + 1];
        if (left.empty() || right.empty() || !has_operator_crossfade(pl, pl.regions[i], pl.regions[i + 1])) continue;
        Piece& head = right.front();
        const std::int64_t d = left.back().offset;
        if (head.offset == d) continue;
        const model::Region& r = pl.regions[i + 1];
        head.offset = d;
        head.lo = std::max<model::Frames>(r.position + d, 0);
        if (right.size() == 1) head.hi = r.end() + d;
    }
}

struct TrackBuild {
    const model::Snapshot& s;
    const std::function<model::Id()>& reserve_id;
    model::Frames min_fade = 240;

    bool run(const model::TrackEdit& t, const model::Playlist& pl, const UnitCuts& u, const std::size_t max_regions,
             model::SetPlaylistRegions& op, TrackPlanStat& stat, std::string& why) {
        std::vector<std::vector<Piece>> per_region;
        for (std::size_t i = 0; i < pl.regions.size(); ++i)
            per_region.push_back(detail::cut_region(pl.regions[i], i, u, stat.clamped));
        share_shift_across_crossfades(pl, per_region);
        std::vector<Piece> pieces;
        for (auto& parts : per_region) pieces.insert(pieces.end(), parts.begin(), parts.end());
        if (!detail::settle(pieces))
            return why = "Sync Tracks could not lay out the regions of " + t.name + "; nothing was applied.", false;
        if (pieces.size() > max_regions)
            return why = t.name + " would hold " + std::to_string(pieces.size()) + " regions, more than the " +
                         std::to_string(max_regions) + " one edit may write; nothing was applied.",
                   false;
        // Ids: each region's first part keeps its id; the new ones are
        // reserved in timeline order, so they are strictly increasing.
        std::vector<model::Id> ids(pieces.size());
        std::map<std::size_t, std::size_t> parts_of;
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const model::Region& r = pl.regions[pieces[i].origin];
            ids[i] = pieces[i].part == 0 ? r.id : reserve_id();
            ++parts_of[pieces[i].origin];
        }
        op.playlist = pl.id;
        op.regions.clear();
        op.crossfades.clear();
        std::map<model::Id, model::Id> last_part;  // region id -> id of its last part
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const model::Region& r = pl.regions[pieces[i].origin];
            model::Region nr = detail::piece_region(r, pieces[i], min_fade);
            nr.id = ids[i];
            if (pieces[i].part > 0) {
                nr.name = r.name + "." + std::to_string(pieces[i].part + 1);
                ++stat.cuts;
            }
            last_part[r.id] = nr.id;
            op.regions.push_back(std::move(nr));
        }
        if (const std::size_t bad = detail::count_overlaps(op.regions))
            return why = "Sync Tracks would overlap " + std::to_string(bad) + " region(s) of " + t.name +
                         "; nothing was applied.",
                   false;
        add_crossfades(pl, pieces, u, last_part, op, stat);
        stat.track = t.id;
        stat.name = t.name;
        stat.regions_before = pl.regions.size();
        stat.regions_after = op.regions.size();
        stat.alternate_playlists = t.playlists.size() > 0 ? t.playlists.size() - 1 : 0;
        return true;
    }

    // Every join Sync makes between discontinuous audio gets a crossfade (or,
    // with no handle, fades both sides); the operator's own joins between two
    // original regions stay as they were.
    void add_crossfades(const model::Playlist& pl, const std::vector<Piece>& pieces, const UnitCuts& u,
                        const std::map<model::Id, model::Id>& last_part, model::SetPlaylistRegions& op,
                        TrackPlanStat& stat) {
        for (std::size_t i = 0; i + 1 < pieces.size(); ++i) {
            if (op.regions[i].end() != op.regions[i + 1].position) continue;
            const Piece& pa = pieces[i];
            const Piece& pb = pieces[i + 1];
            if (pa.origin != pb.origin) {
                if (keep_operator_join(pl, pieces, i, last_part, op)) continue;
            }
            add_sync_crossfade(pieces, i, u, op, stat);
        }
    }

    // True when the join at `i` is one the operator made between two
    // original regions: their crossfade is carried over unchanged, and a
    // butt join that Sync moved as a whole (both sides by the same offset,
    // neither trimmed) is left bare as it was.
    bool keep_operator_join(const model::Playlist& pl, const std::vector<Piece>& pieces, std::size_t i,
                            const std::map<model::Id, model::Id>& last_part, model::SetPlaylistRegions& op) const {
        const Piece& pa = pieces[i];
        const Piece& pb = pieces[i + 1];
        const model::Region& ra = pl.regions[pa.origin];
        const model::Region& rb = pl.regions[pb.origin];
        const model::Region& a = op.regions[i];
        const model::Region& b = op.regions[i + 1];
        if (pb.part == 0 && last_part.at(ra.id) == a.id) {
            for (const auto& old : pl.crossfades)
                if (old.left == ra.id && old.right == rb.id) {
                    model::Crossfade x;
                    x.left = a.id;
                    x.right = b.id;
                    x.shape = old.shape;
                    x.align = old.align;
                    // The operator's crossfade drew on handles beyond the spans when it
                    // was made; it is kept as it was, at the same place on both regions.
                    x.length = old.length;
                    if (x.length > 0) op.crossfades.push_back(x);
                    return true;
                }
        }
        return ra.end() == rb.position && pa.offset == pb.offset && a.end() == ra.end() + pa.offset &&
               b.position == rb.position + pb.offset;
    }

    // The join where piece `i + 1` starts is a stretch boundary of the unit
    // (any later stretch: a dropped short part leaves the numbers
    // non-consecutive), so its shape and length are that join's.
    void add_sync_crossfade(const std::vector<Piece>& pieces, std::size_t i, const UnitCuts& u,
                            model::SetPlaylistRegions& op, TrackPlanStat& stat) {
        model::Region& a = op.regions[i];
        model::Region& b = op.regions[i + 1];
        const Piece& pb = pieces[i + 1];
        model::Crossfade x;
        x.left = a.id;
        x.right = b.id;
        x.align = model::Align::Pre;
        x.shape = model::FadeShape::SCurve;
        model::Frames want = min_fade;
        if (pb.stretch > pieces[i].stretch && pb.stretch - 1 < u.joins.size()) {
            const auto& j = u.joins[pb.stretch - 1];
            x.shape = to_fade_shape(j.shape);
            want = j.crossfade;
        }
        x.length = fit_crossfade(want, min_fade, a, b);
        if (x.length > 0) {
            op.crossfades.push_back(x);
            ++stat.crossfades;
        } else {
            fade_both_sides(a, b, min_fade);
            ++stat.bare_joins;
        }
    }
};

}  // namespace

std::uint64_t playlists_fingerprint(const model::Snapshot& s, const std::vector<std::uint64_t>& tracks) {
    std::uint64_t h = 1469598103934665603ull;
    for (auto id : tracks) {
        h = mix(h, id);
        const model::TrackEdit* t = find_track(s, model::Id(id));
        const model::Playlist* p = t ? active(*t) : nullptr;
        if (!p) continue;
        h = mix(h, p->id);
        for (const auto& r : p->regions) {
            h = mix(h, r.id);
            h = mix(h, std::uint64_t(r.position));
            h = mix(h, std::uint64_t(r.length));
            h = mix(h, std::uint64_t(r.source_offset));
        }
    }
    return h == 0 ? 1 : h;
}

std::vector<std::uint64_t> applied_tracks(const analyze::SyncReport& r) {
    std::vector<std::uint64_t> v;
    for (const auto& u : r.units)
        if (u.applied) v.insert(v.end(), u.track_ids.begin(), u.track_ids.end());
    return v;
}

bool build_sync_plan(const analyze::SyncReport& report, const model::Snapshot& s, std::uint64_t fingerprint,
                     const std::function<model::Id()>& reserve_id, const SyncPlanLimits& limits, SyncPlan& out,
                     std::string& why) {
    const std::size_t max_regions = limits.max_regions ? limits.max_regions : model::kMaxPlaylistRegions;
    const std::size_t max_members = limits.max_members ? limits.max_members : model::kMaxCompoundMembers;
    const auto tracks = applied_tracks(report);
    if (tracks.empty()) return why = "No track needs moving; nothing was applied.", false;
    if (tracks.size() > max_members)
        return why = "Sync Tracks would edit " + std::to_string(tracks.size()) + " tracks; one undo step holds at most " +
                     std::to_string(max_members) + ". Analyse fewer tracks at a time; nothing was applied.",
               false;
    if (fingerprint != 0 && playlists_fingerprint(s, tracks) != fingerprint)
        return why = "The tracks were edited after the analysis; analyse again. Nothing was applied.", false;
    const double rate = double(s.settings.sample_rate ? s.settings.sample_rate : report.sample_rate);
    if (report.sample_rate != 0 && std::uint32_t(rate) != report.sample_rate)
        return why = "The session's sample rate is not the analysis's; nothing was applied.", false;
    SyncPlan plan;
    plan.compound.label = kSyncApplyLabel;
    TrackBuild build{s, reserve_id, std::max<model::Frames>(1, model::Frames(rate * 0.005))};
    for (const auto& u : report.units) {
        if (!u.applied) continue;
        UnitCuts cuts;
        for (const auto& seg : u.segments) cuts.offsets.push_back(seg.offset);
        cuts.joins = u.joins;
        // L_min: about three quarters of a beat (ADR-0353 amendment).
        cuts.min_piece = std::int64_t(report.tempo_found && report.bpm > 0.0 ? 0.75 * rate * 60.0 / report.bpm : rate * 0.375);
        for (auto id : u.track_ids) {
            const model::TrackEdit* t = find_track(s, model::Id(id));
            const model::Playlist* pl = t ? active(*t) : nullptr;
            if (!t || !pl || t->kind != model::TrackKind::Audio)
                return why = "Track " + (t ? t->name : std::to_string(id)) +
                             " is no longer an audio track of the session; nothing was applied.",
                       false;
            model::SetPlaylistRegions op;
            TrackPlanStat stat;
            if (!build.run(*t, *pl, cuts, max_regions, op, stat, why)) return false;
            plan.compound.ops.push_back(std::move(op));
            plan.tracks.push_back(stat);
            if (stat.clamped) plan.notes.push_back(t->name + ": head trimmed at the session start (a shift would have put audio before frame 0).");
            if (stat.alternate_playlists)
                plan.notes.push_back(t->name + ": " + std::to_string(stat.alternate_playlists) +
                                     " alternate playlist(s) not synced; switching to one after Apply plays unsynced audio.");
            if (stat.bare_joins)
                plan.notes.push_back(t->name + ": " + std::to_string(stat.bare_joins) +
                                     " join(s) without enough handle for a crossfade, faded out and in at the cut instead.");
        }
    }
    std::string text, err;
    if (!model::encode_operation(model::Operation(plan.compound), text, err))
        return why = "Sync Tracks could not encode the edit: " + err, false;
    plan.encoded_bytes = text.size();
    if (limits.max_encoded_bytes && text.size() > limits.max_encoded_bytes)
        return why = "The edit would take " + std::to_string(text.size() / 1024) + " KiB, more than the " +
                     std::to_string(limits.max_encoded_bytes / 1024) +
                     " KiB one message may carry. Analyse fewer tracks at a time; nothing was applied.",
               false;
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_sync_tracks
