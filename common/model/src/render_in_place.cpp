// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/render_in_place.h"

#include <algorithm>
#include <utility>

#include "stereo_combine_detail.h"

namespace sonora::model {

namespace {

const TrackEdit* find_track(const Snapshot& s, Id id) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == id) return t.get();
    }
    return nullptr;
}

const Playlist* find_playlist(const TrackEdit& t, Id id) {
    for (const auto& p : t.playlists) {
        if (p->id == id) return p.get();
    }
    return nullptr;
}

std::string unique_playlist_name(const Snapshot& s, const std::string& base) {
    if (!playlist_name_taken(s, base)) return base;
    for (int n = 2; n < 10000; ++n) {
        const std::string c = base + " " + std::to_string(n);
        if (!playlist_name_taken(s, c)) return c;
    }
    return base;
}

}  // namespace

const char* render_kind_name(RenderKind k) {
    switch (k) {
        case RenderKind::Freeze: return "freeze";
        case RenderKind::Commit: return "commit";
        case RenderKind::Process: break;
    }
    return "process";
}

const Playlist* frozen_playlist(const TrackEdit& t) {
    const Playlist* p = find_playlist(t, t.active_playlist);
    return p != nullptr && p->freeze ? p : nullptr;
}

std::vector<Id> active_inserts(const TrackEdit& t) {
    std::vector<const Insert*> list;
    for (const Insert& i : t.inserts) {
        if (i.active) list.push_back(&i);
    }
    std::sort(list.begin(), list.end(),
              [](const Insert* a, const Insert* b) { return a->slot < b->slot; });
    std::vector<Id> ids;
    for (const Insert* i : list) ids.push_back(i->id);
    return ids;
}

bool render_insert_valid(const Snapshot& s, Id track, Id insert, std::string& why) {
    why.clear();
    const TrackEdit* t = find_track(s, track);
    if (t == nullptr) {
        why = "no such track; nothing was rendered";
        return false;
    }
    const std::vector<Id> inserts = active_inserts(*t);
    if (std::find(inserts.begin(), inserts.end(), insert) == inserts.end()) {
        why = "that plug-in is not an active insert of " + t->name + "; nothing was rendered";
        return false;
    }
    const InsertMix* mix = s.mix.find_insert(insert);
    if (mix != nullptr && mix->bypass) {
        why = "that plug-in is bypassed on " + t->name +
              ", so processing would print the dry signal; un-bypass it first";
        return false;
    }
    return true;
}

namespace {

// Every print passes the strip's trim, phase and filters, which must act on
// it only once (ADR-0387 §5). A frozen track plays past them and a Commit
// sets them to neutral; a Process prints part of a track, and the rest still
// needs them.
bool strip_top_neutral(const Snapshot& s, Id track) {
    const TrackMix* m = s.mix.find(track);
    return m == nullptr ||
           (m->input_stage.is_default() && !m->filters.hp.enabled && !m->filters.lp.enabled);
}

}  // namespace

bool render_range_of(const Snapshot& s, Id track, RenderKind kind, Frames sel_start,
                     Frames sel_end, RenderRange& out, std::string& why) {
    out = RenderRange{};
    why.clear();
    const std::string what = kind == RenderKind::Process ? "process" : render_kind_name(kind);
    const TrackEdit* t = find_track(s, track);
    if (t == nullptr) {
        why = "no such track; nothing was rendered";
        return false;
    }
    if (t->kind != TrackKind::Audio) {
        why = t->name + " is a MIDI track, and only audio is rendered; nothing to " + what;
        return false;
    }
    if (frozen_playlist(*t) != nullptr) {
        why = t->name + " is frozen already; unfreeze it first";
        return false;
    }
    if (active_inserts(*t).empty()) {
        why = t->name + " has no active plug-in insert, so there is nothing to " + what;
        return false;
    }
    const Playlist* p = find_playlist(*t, t->active_playlist);
    if (p == nullptr || p->regions.empty()) {
        why = t->name + " holds no audio to " + what;
        return false;
    }
    if (kind == RenderKind::Process && !strip_top_neutral(s, track)) {
        why = t->name + " has its input trim, phase or filters in, which the processed part would "
              "play through twice; set them to neutral first, or commit or freeze the track";
        return false;
    }
    if (kind == RenderKind::Process) {
        if (sel_end <= sel_start) {
            why = "select a range on " + t->name + " to process";
            return false;
        }
        out.start = std::max<Frames>(0, sel_start);
        out.end = sel_end;
        return true;
    }
    out.start = p->regions.front().position;
    out.end = p->regions.back().end();
    for (const Region& r : p->regions) out.end = std::max(out.end, r.end());
    return true;
}

bool render_members(const Snapshot& s, const RenderPlacement& pl,
                    const std::function<Id()>& next_id, std::vector<Member>& out,
                    std::string& why) {
    out.clear();
    why.clear();
    const TrackEdit* t = find_track(s, pl.track);
    if (t == nullptr) {
        why = "no such track; nothing was rendered";
        return false;
    }
    if (frozen_playlist(*t) != nullptr) {
        why = t->name + " is frozen already; unfreeze it first";
        return false;
    }
    const Playlist* from = find_playlist(*t, t->active_playlist);
    if (from == nullptr) {
        why = t->name + " has no active playlist; nothing was rendered";
        return false;
    }
    const auto src = std::find_if(s.sources->sources.begin(), s.sources->sources.end(),
                                  [&](const Source& e) { return e.id == pl.source; });
    if (src == s.sources->sources.end()) {
        why = "the rendered file is not in the session; nothing was rendered";
        return false;
    }
    if (src->channels != t->channels) {
        why = "the rendered file has " + std::to_string(src->channels) + " channels, " + t->name +
              " has " + std::to_string(t->channels) + "; nothing was rendered";
        return false;
    }
    if (src->length <= 0) {
        why = "the rendered file is empty; nothing was rendered";
        return false;
    }
    std::vector<Id> inserts = active_inserts(*t);
    if (inserts.empty()) {
        why = t->name + " has no active plug-in insert; nothing was rendered";
        return false;
    }
    if (pl.only_insert != 0) {
        if (pl.kind != RenderKind::Process) {
            why = "only Process Selection runs through one plug-in; " + t->name +
                  " is printed through its whole chain";
            return false;
        }
        if (!render_insert_valid(s, pl.track, pl.only_insert, why)) return false;
        // Its effect is in the audio now; the others' is not, so they stay.
        inserts = {pl.only_insert};
    }

    Region r;
    r.name = pl.name;
    r.position = pl.start;
    r.length = src->length;
    r.source_offset = 0;
    for (std::uint16_t ch = 0; ch < t->channels; ++ch) r.channels.push_back({pl.source, ch});

    Id playlist = 0;
    if (pl.kind == RenderKind::Process) {
        DuplicatePlaylist dup;
        dup.track = pl.track;
        dup.source = from->id;
        dup.name = next_playlist_name(s, pl.track);
        const std::size_t ids = duplicate_playlist_ids(s, dup);
        if (ids == 0) {
            why = "the playlist cannot be copied; nothing was rendered";
            return false;
        }
        // The copy and its regions take consecutive ids from the first.
        playlist = next_id();
        for (std::size_t i = 1; i < ids; ++i) next_id();
        dup.playlist = playlist;
        out.push_back(std::move(dup));
    } else {
        AddPlaylist add;
        add.track = pl.track;
        playlist = next_id();
        add.playlist = playlist;
        add.name = unique_playlist_name(
            s, pl.kind == RenderKind::Freeze ? t->name + " (frozen)" : t->name + " (committed)");
        if (pl.kind == RenderKind::Freeze) add.freeze = PlaylistFreeze{from->id, inserts};
        out.push_back(std::move(add));
    }
    r.id = next_id();
    out.push_back(PlaceRegion{playlist, std::move(r), next_id()});
    out.push_back(SetActivePlaylist{pl.track, playlist});
    for (const Id i : inserts) out.push_back(SetInsertActive{i, false});
    if (pl.kind == RenderKind::Commit && !strip_top_neutral(s, pl.track)) {
        TrackMix mix = *s.mix.find(pl.track);
        mix.input_stage = InputStage{};
        mix.filters = TrackFilters{};
        out.push_back(SetMix{std::move(mix)});
    }
    return true;
}

bool stereo_commit_members(const Snapshot& s, const RenderPlacement& pl, Id first_id,
                           std::vector<Member>& out, std::string& why) {
    namespace sd = stereo_detail;
    out.clear();
    why.clear();
    const TrackEdit* t = find_track(s, pl.track);
    if (t == nullptr || t->kind != TrackKind::Audio || t->channels != 1 ||
        pl.kind != RenderKind::Commit) {
        why = "only the commit of a mono audio track makes a stereo track; nothing was rendered";
        return false;
    }
    if (frozen_playlist(*t) != nullptr) {
        why = t->name + " is frozen already; unfreeze it first";
        return false;
    }
    const Source* src = s.sources->find(pl.source);
    if (src == nullptr || src->channels != 2 || src->length <= 0) {
        why = "the rendered file is not a stereo file of the session; nothing was rendered";
        return false;
    }
    const std::vector<Id> inserts = active_inserts(*t);
    if (inserts.empty()) {
        why = t->name + " has no active plug-in insert; nothing was rendered";
        return false;
    }

    Compound c;
    sd::IdCounter ids{first_id};
    AddPlaylist empty;
    empty.track = t->id;
    empty.playlist = ids.take();
    empty.name = unique_playlist_name(s, t->name + " (committed)");
    const Id silent = empty.playlist;
    c.ops.emplace_back(std::move(empty));
    c.ops.emplace_back(SetActivePlaylist{t->id, silent});
    for (const Id i : inserts) c.ops.emplace_back(SetInsertActive{i, false});

    const TrackMix* found = s.mix.find(t->id);
    TrackMix mix = found != nullptr ? *found : TrackMix{};
    const std::uint16_t in = mix.input.empty() ? std::uint16_t{0} : mix.input.front();
    mix.input = {in, static_cast<std::uint16_t>(in + 1)};
    mix.input_stage = InputStage{};
    mix.filters = TrackFilters{};
    const std::string name = t->name + " Committed";
    sd::Order order{track_order(*s.edit)};
    Id track = 0, playlist = 0;
    sd::add_track(c, ids, order, order.index_of(t->id) + 1, name, 2, unique_playlist_name(s, name),
                  mix, t->colour, track, playlist);

    Region r;
    r.id = ids.take();
    r.name = pl.name;
    r.position = pl.start;
    r.length = src->length;
    r.source_offset = 0;
    for (std::uint16_t ch = 0; ch < 2; ++ch) r.channels.push_back({pl.source, ch});
    c.ops.emplace_back(PlaceRegion{playlist, std::move(r), 0});

    // The strip without its inserts: they are in the print, and so are their
    // lanes. The widened track was panned as a stereo one, so its pan lane
    // means the same on the new track; copy_strip() leaves pan lanes out.
    TrackEdit strip = *t;
    strip.inserts.clear();
    std::vector<std::string> dropped;
    sd::copy_strip(c, ids, s, strip, track, dropped);
    for (const auto& lane : t->automation) {
        if (lane->param != AutomationParam::Pan) continue;
        EditAutomation pan;
        pan.track = track;
        pan.param = AutomationParam::Pan;
        pan.from = 0;
        pan.to = kMaxInteger;
        pan.points = lane->points;
        c.ops.emplace_back(std::move(pan));
    }
    sd::carry_memberships(c, *s.edit, t->id, {t->id, track}, 0, dropped);
    out = std::move(c.ops);
    return true;
}

bool unfreeze_members(const Snapshot& s, Id track, std::vector<Member>& out, std::string& why) {
    out.clear();
    why.clear();
    const TrackEdit* t = find_track(s, track);
    if (t == nullptr) {
        why = "no such track; nothing was unfrozen";
        return false;
    }
    const Playlist* frozen = frozen_playlist(*t);
    if (frozen == nullptr) {
        why = t->name + " is not frozen";
        return false;
    }
    if (find_playlist(*t, frozen->freeze->from) == nullptr) {
        why = "the playlist " + t->name + " was frozen from is gone; its frozen audio stays as it is";
        return false;
    }
    out.push_back(SetActivePlaylist{track, frozen->freeze->from});
    for (const Id i : frozen->freeze->inserts) {
        const bool still = std::any_of(t->inserts.begin(), t->inserts.end(),
                                       [i](const Insert& in) { return in.id == i; });
        if (still) out.push_back(SetInsertActive{i, true});
    }
    out.push_back(RemovePlaylist{track, frozen->id});
    return true;
}

}  // namespace sonora::model
