// SPDX-License-Identifier: GPL-3.0-or-later
#include "plan_builder_regions.h"

#include "edge_declick.h"

namespace sonora::plan_regions {
namespace {

std::string str(uint64_t v) { return std::to_string(v); }

FadeCurve curve(model::FadeShape s) { return static_cast<FadeCurve>(static_cast<uint8_t>(s)); }

const model::Playlist* active_playlist(const model::TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
}

// A source's slot, asked of the registry once per build.
SlotOutcome lookup(SourceLookup& sources, const model::Source& src, uint32_t& slot,
                   std::string& error) {
    if (const auto it = sources.slot_of.find(src.id); it != sources.slot_of.end()) {
        slot = it->second;
        return SlotOutcome::Ready;
    }
    if (sources.missing.count(src.id) != 0) return SlotOutcome::Missing;
    std::string why;
    const SlotOutcome got = sources.slot(src, slot, why);
    switch (got) {
        case SlotOutcome::Ready: sources.slot_of.emplace(src.id, slot); break;
        case SlotOutcome::Missing: {
            MissingRef& m = sources.missing[src.id];
            m.source = src.id;
            m.path = src.path;
            m.reason = why;
            break;
        }
        case SlotOutcome::Refused: error = why; break;
    }
    return got;
}

void count_clip(SourceLookup& sources, model::Id source, model::Id track) {
    MissingRef& m = sources.missing[source];
    ++m.clips;
    if (m.tracks.empty() || m.tracks.back() != track) m.tracks.push_back(track);
}

// `regions` are the ones `segs` play, one for one.
void declick(const model::Snapshot& snapshot, const std::vector<const model::Region*>& regions,
             int64_t frames, std::vector<PlanSegment>& segs) {
    if (frames <= 0) return;
    std::vector<DeclickClip> clips(segs.size());
    for (std::size_t i = 0; i < segs.size(); ++i) {
        DeclickClip& c = clips[i];
        const PlanSegment& s = segs[i];
        c.start = s.start;
        c.end = s.end;
        c.source_offset = s.source_offset;
        c.fade_in_end = s.fade_in_end;
        c.fade_out_start = s.fade_out_start;
        c.fade_in_shape = s.fade_in_shape;
        c.fade_out_shape = s.fade_out_shape;
        set_declick_source(snapshot, *regions[i], c);
    }
    declick_edges(clips, frames);
    for (std::size_t i = 0; i < segs.size(); ++i) {
        const DeclickClip& c = clips[i];
        PlanSegment& s = segs[i];
        s.start = c.start;
        s.end = c.end;
        s.source_offset = c.source_offset;
        s.fade_in_end = c.fade_in_end;
        s.fade_out_start = c.fade_out_start;
        s.fade_in_shape = c.fade_in_shape;
        s.fade_out_shape = c.fade_out_shape;
    }
}

}  // namespace

bool flatten_track(const model::Snapshot& snapshot, const model::TrackEdit& t,
                   const std::string& where, SourceLookup& sources, int64_t declick_frames,
                   std::vector<PlanAutoPoint>& gain_points, std::vector<PlanSegment>& segs,
                   std::string& error) {
    const model::Playlist* pl = active_playlist(t);
    if (!pl) {
        error = where + ": its active playlist does not exist";
        return false;
    }
    std::unordered_map<model::Id, std::size_t> index;
    std::vector<bool> kept;
    for (const model::Region& r : pl->regions) {
        PlanSegment s;
        s.start = r.position;
        s.end = r.end();
        s.source_offset = r.source_offset;
        s.channels = t.channels;
        s.gain = gain_of_db(r.gain_db);
        s.gain_first = static_cast<uint32_t>(gain_points.size());
        plan_gain_line(r, gain_points);
        s.gain_count = static_cast<uint32_t>(gain_points.size()) - s.gain_first;
        s.fade_in_end = r.position + r.fade_in.length;
        s.fade_in_shape = curve(r.fade_in.shape);
        s.fade_out_start = r.end() - r.fade_out.length;
        s.fade_out_shape = curve(r.fade_out.shape);
        if (r.channels.size() != t.channels) {
            error = where + ", region " + str(r.id) + ": " + str(r.channels.size()) +
                    " source channels for a " + str(t.channels) + "-channel track";
            return false;
        }
        bool silent = false;
        for (uint16_t c = 0; c < t.channels; ++c) {
            const model::Source* src = snapshot.sources->find(r.channels[c].source);
            if (!src) {
                error = where + ", region " + str(r.id) + ": source " +
                        str(r.channels[c].source) + " is not in the pool";
                return false;
            }
            uint32_t slot = 0;
            switch (lookup(sources, *src, slot, error)) {
                case SlotOutcome::Refused: return false;
                case SlotOutcome::Missing:
                    // Counted once per region, even when both its channels
                    // name the file.
                    if (!silent || r.channels[0].source != src->id) count_clip(sources, src->id, t.id);
                    silent = true;
                    break;
                case SlotOutcome::Ready:
                    s.source_slot[c] = slot;
                    s.source_channel[c] = r.channels[c].channel;
                    break;
            }
        }
        index[r.id] = segs.size();
        segs.push_back(s);
        // Left out as a muted region is (ADR-0301): its crossfade partner
        // still takes the crossfade's shape, so it fades over the span alone
        // and nothing else moves.
        kept.push_back(!r.mute && !silent);
    }
    for (const model::Crossfade& x : pl->crossfades) {
        const auto l = index.find(x.left);
        const auto r = index.find(x.right);
        if (l == index.end() || r == index.end()) {
            error = where + ": a crossfade names region " + str(x.left) + " or " +
                    str(x.right) + ", which the playlist does not hold";
            return false;
        }
        model::Frames before = 0;
        model::Frames after = 0;
        model::crossfade_extent(x, before, after);
        PlanSegment& left = segs[l->second];
        PlanSegment& right = segs[r->second];
        const int64_t cut = right.start;
        left.end = cut + after;
        left.fade_out_start = cut - before;
        left.fade_out_shape = curve(x.shape);
        right.start = cut - before;
        right.source_offset -= before;
        right.fade_in_end = cut + after;
        right.fade_in_shape = curve(x.shape);
    }
    std::vector<PlanSegment> playing;
    std::vector<const model::Region*> regions;
    for (std::size_t i = 0; i < segs.size(); ++i) {
        if (!kept[i]) continue;
        playing.push_back(segs[i]);
        regions.push_back(&pl->regions[i]);
    }
    segs.swap(playing);
    declick(snapshot, regions, declick_frames, segs);
    for (std::size_t i = 0; i < segs.size(); ++i) {
        // The audio thread indexes the chunk buffer from source_offset
        // unchecked; a crossfade has just moved it back by its length.
        if (segs[i].source_offset < 0 || segs[i].end <= segs[i].start) {
            error = where + ": a segment at " + str(segs[i].start) +
                    " starts before its source or is empty";
            return false;
        }
        if (i == 0) continue;
        // What the audio thread's cursor and binary search rely on.
        if (segs[i].start < segs[i - 1].start || segs[i].end < segs[i - 1].end) {
            error = where + ": segments out of order at " + str(segs[i].start);
            return false;
        }
    }
    return true;
}

}  // namespace sonora::plan_regions
