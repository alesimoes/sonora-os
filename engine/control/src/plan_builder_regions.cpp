// SPDX-License-Identifier: GPL-3.0-or-later
#include "plan_builder_regions.h"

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

}  // namespace

bool flatten_track(const model::Snapshot& snapshot, const model::TrackEdit& t,
                   const std::string& where, const SourceSlot& source_slot,
                   std::unordered_map<model::Id, uint32_t>& slot_of,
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
        for (uint16_t c = 0; c < t.channels; ++c) {
            const model::Source* src = snapshot.sources->find(r.channels[c].source);
            if (!src) {
                error = where + ", region " + str(r.id) + ": source " +
                        str(r.channels[c].source) + " is not in the pool";
                return false;
            }
            auto it = slot_of.find(src->id);
            if (it == slot_of.end()) {
                uint32_t slot = 0;
                if (!source_slot(*src, slot, error)) return false;
                it = slot_of.emplace(src->id, slot).first;
            }
            s.source_slot[c] = it->second;
            s.source_channel[c] = r.channels[c].channel;
        }
        index[r.id] = segs.size();
        segs.push_back(s);
        kept.push_back(!r.mute);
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
    for (std::size_t i = 0; i < segs.size(); ++i) {
        if (kept[i]) playing.push_back(segs[i]);
    }
    segs.swap(playing);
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
