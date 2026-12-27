// SPDX-License-Identifier: GPL-3.0-or-later
//
// Combine to Stereo and Split to Mono (ADR-0279 sections 3 to 5). Every
// refusal is decided before a member is built, so a refused plan carries no
// edit; the engine applies an accepted one as one Compound, one undo step.
#include <algorithm>
#include <cstdio>
#include <utility>

#include "sonora/model/stereo_combine_planner.h"
#include "sonora/model/stereo_pair.h"
#include "stereo_combine_detail.h"

namespace sonora::model {

using namespace stereo_detail;

namespace {

std::string quoted(const std::string& name) { return "\"" + name + "\""; }

std::string balance_text(float pan) {
    char text[48];
    std::snprintf(text, sizeof text, "balance %+.2f", static_cast<double>(pan));
    return text;
}

// The causes both commands share, in the order the notice names them.
bool common_refusal(const TrackEdit& t, const char* command, StereoPlan& out) {
    if (frozen(t)) {
        out = refuse(StereoRefusalCause::ArmedOrFrozen,
                     std::string(command) + " changed nothing: " + quoted(t.name) +
                         " is frozen; unfreeze it first");
        return true;
    }
    if (inactive_playlist_holds_clips(t)) {
        out = refuse(StereoRefusalCause::InactivePlaylist,
                     std::string(command) + " changed nothing: " + quoted(t.name) +
                         " has clips on a playlist that is not the active one; delete that "
                         "playlist or its clips first");
        return true;
    }
    if (active_playlist(t) == nullptr) {
        out = refuse(StereoRefusalCause::NotTwoMonoAudio,
                     std::string(command) + " changed nothing: " + quoted(t.name) +
                         " has no active playlist");
        return true;
    }
    return false;
}

std::vector<StereoSpan> spans_of(const Playlist& p) {
    std::vector<StereoSpan> out;
    out.reserve(p.regions.size());
    for (const Region& r : p.regions) out.push_back({r.position, r.length, r.source_offset});
    return out;
}

StereoPlan unpaired(const TrackEdit& on, const Region& clip, const TrackEdit& other) {
    return refuse(StereoRefusalCause::UnpairedClip,
                  "Combine to Stereo changed nothing: clip " + quoted(clip.name) + " on " +
                      quoted(on.name) + " at sample " + std::to_string(clip.position) +
                      " has no clip on " + quoted(other.name) + " within " +
                      std::to_string(kStereoFoldTolerance) + " samples of it");
}

StereoPlan too_large(const char* command, std::size_t members) {
    return refuse(StereoRefusalCause::NotTwoMonoAudio,
                  std::string(command) + " changed nothing: it takes " + std::to_string(members) +
                      " steps and one edit holds at most " +
                      std::to_string(kMaxCompoundMembers) +
                      "; consolidate or delete clips first");
}

// The right side's clips, paired with the left's, as two-channel clips with
// the left's edges, fades and gain.
std::vector<Region> paired_clips(const Playlist& lp, const Playlist& rp, const StereoMatch& m,
                                 std::vector<std::string>& dropped) {
    std::vector<Region> out;
    bool gain = false, fades = false;
    for (const auto& [li, ri] : m.pairs) {
        const Region& l = lp.regions[li];
        const Region& r = rp.regions[ri];
        Region both = l;
        both.channels = {l.channels.front(), r.channels.front()};
        gain = gain || r.gain_db != l.gain_db || r.gain_line != l.gain_line;
        fades = fades || !(r.fade_in == l.fade_in) || !(r.fade_out == l.fade_out);
        out.push_back(std::move(both));
    }
    std::sort(out.begin(), out.end(),
              [](const Region& a, const Region& b) { return a.position < b.position; });
    if (gain) dropped.emplace_back("R clip gain");
    if (fades) dropped.emplace_back("R fades");
    if (rp.crossfades.size() != lp.crossfades.size()) dropped.emplace_back("R crossfades");
    return out;
}

void right_strip_dropped(const Snapshot& s, const TrackEdit& r, const TrackMix& kept,
                         std::vector<std::string>& dropped) {
    const TrackMix* rm = s.mix.find(r.id);
    if (rm != nullptr && rm->gain_db != kept.gain_db) {
        dropped.push_back("R fader " + db_text(rm->gain_db));
    }
    // A side inverted on its own is what a combine would undo in silence.
    if (rm != nullptr && rm->input_stage != kept.input_stage) {
        dropped.emplace_back("R input trim and phase");
    }
    if (rm != nullptr && rm->filters != kept.filters) dropped.emplace_back("R strip filters");
    if (!r.inserts.empty()) {
        std::string names;
        for (const Insert& i : r.inserts) names += (names.empty() ? "" : ", ") + i.plugin.name;
        dropped.push_back("R inserts (" + names + ")");
    }
    if (!r.sends.empty()) dropped.emplace_back("R sends");
    const bool lanes = std::any_of(r.automation.begin(), r.automation.end(), [](const auto& l) {
        return l->param != AutomationParam::Pan;
    });
    if (lanes) dropped.emplace_back("R automation");
}

TrackMix combined_mix(const Snapshot& s, Id l, Id r, std::vector<std::string>& dropped) {
    const TrackMix* lm = s.mix.find(l);
    const TrackMix* rm = s.mix.find(r);
    TrackMix mix = lm != nullptr ? *lm : TrackMix{};
    const std::uint16_t in_l = lm != nullptr && !lm->input.empty() ? lm->input.front() : 0;
    const std::uint16_t in_r = rm != nullptr && !rm->input.empty()
                                   ? rm->input.front()
                                   : static_cast<std::uint16_t>(in_l + 1);
    mix.input = {in_l, in_r};
    const float pan_l = lm != nullptr ? lm->pan : 0.0f;
    const float pan_r = rm != nullptr ? rm->pan : 0.0f;
    mix.pan = (pan_l + pan_r) / 2.0f;
    if (pan_l != -1.0f || pan_r != 1.0f) dropped.push_back(balance_text(mix.pan));
    return mix;
}

}  // namespace

StereoPlan ModelStereoPlanner::plan_combine(const Snapshot& s, Id left_track,
                                            Id right_track) const {
    const char* const command = "Combine to Stereo";
    const TrackEdit* l = find_track(s, left_track);
    const TrackEdit* r = find_track(s, right_track);
    const auto mono_audio = [](const TrackEdit* t) {
        return t != nullptr && t->kind == TrackKind::Audio && t->channels == 1;
    };
    if (l == r || !mono_audio(l) || !mono_audio(r)) {
        return refuse(StereoRefusalCause::NotTwoMonoAudio,
                      "Combine to Stereo changed nothing: it needs two mono audio tracks");
    }
    StereoPlan out;
    if (common_refusal(*l, command, out) || common_refusal(*r, command, out)) return out;
    const Playlist& lp = *active_playlist(*l);
    const Playlist& rp = *active_playlist(*r);
    const StereoMatch m = match_stereo_spans(spans_of(lp), spans_of(rp));
    if (!m.lone_left.empty()) return unpaired(*l, lp.regions[m.lone_left.front()], *r);
    if (!m.lone_right.empty()) return unpaired(*r, rp.regions[m.lone_right.front()], *l);

    std::string name;
    if (!stereo_names_pair(l->name, r->name, name)) name = l->name;
    out.compound.label = command;
    Compound& c = out.compound;
    IdCounter ids{s.next_id};
    Order order{track_order(*s.edit)};
    const TrackMix mix = combined_mix(s, left_track, right_track, out.dropped);
    right_strip_dropped(s, *r, mix, out.dropped);

    remove_track(c, order, right_track);
    Id track = 0, playlist = 0;
    add_track(c, ids, order, order.index_of(left_track), name, 2, lp.name, mix, l->colour, track,
              playlist);
    place_clips(c, ids, playlist, paired_clips(lp, rp, m, out.dropped), lp.crossfades);
    copy_strip(c, ids, s, *l, track, out.dropped);
    carry_memberships(c, *s.edit, left_track, {track}, right_track, out.dropped);
    remove_track(c, order, left_track);
    if (c.ops.size() > kMaxCompoundMembers) return too_large(command, c.ops.size());
    return out;
}

StereoPlan ModelStereoPlanner::plan_split(const Snapshot& s, Id stereo_track) const {
    const char* const command = "Split to Mono";
    const TrackEdit* t = find_track(s, stereo_track);
    if (t == nullptr || t->kind != TrackKind::Audio || t->channels != 2) {
        return refuse(StereoRefusalCause::NotStereoAudio,
                      "Split to Mono changed nothing: it needs a stereo audio track");
    }
    StereoPlan out;
    if (common_refusal(*t, command, out)) return out;
    const Playlist& p = *active_playlist(*t);
    const TrackMix* found = s.mix.find(stereo_track);
    const TrackMix mix = found != nullptr ? *found : TrackMix{};
    if (mix.pan != 0.0f) out.dropped.push_back(balance_text(mix.pan));

    out.compound.label = command;
    Compound& c = out.compound;
    IdCounter ids{s.next_id};
    Order order{track_order(*s.edit)};
    std::vector<Id> made;
    for (std::uint16_t side = 0; side < 2; ++side) {
        TrackMix m = mix;
        m.input = {side < mix.input.size() ? mix.input[side] : side};
        m.pan = side == 0 ? -1.0f : 1.0f;
        const std::size_t at =
            side == 0 ? order.index_of(stereo_track) : order.index_of(made.front()) + 1;
        Id track = 0, playlist = 0;
        add_track(c, ids, order, at, t->name + (side == 0 ? " L" : " R"), 1, p.name, m, t->colour,
                  track, playlist);
        made.push_back(track);
        std::vector<Region> clips = p.regions;
        for (Region& r : clips) r.channels = {r.channels.at(side)};
        place_clips(c, ids, playlist, clips, p.crossfades);
        copy_strip(c, ids, s, *t, track, out.dropped);
        carry_memberships(c, *s.edit, stereo_track, made, 0, out.dropped);
        // Before the right side is added, so the session never holds more
        // than one track over its count while the members apply.
        if (side == 0) remove_track(c, order, stereo_track);
    }
    if (c.ops.size() > kMaxCompoundMembers) return too_large(command, c.ops.size());
    return out;
}

bool order_stereo_sides(const Snapshot& s, Id a, Id b, Id& left, Id& right) {
    const TrackEdit* ta = find_track(s, a);
    const TrackEdit* tb = find_track(s, b);
    if (ta == nullptr || tb == nullptr || a == b) return false;
    std::string stem;
    bool a_left = false;
    if (ta->name != tb->name && stereo_names_pair(ta->name, tb->name, stem)) {
        a_left = true;
    } else if (ta->name != tb->name && stereo_names_pair(tb->name, ta->name, stem)) {
        a_left = false;
    } else {
        const std::vector<Id> order = track_order(*s.edit);
        a_left = std::find(order.begin(), order.end(), a) < std::find(order.begin(), order.end(), b);
    }
    left = a_left ? a : b;
    right = a_left ? b : a;
    return true;
}

bool find_stereo_partner(const Snapshot& s, Id track, Id& left, Id& right) {
    const auto& tracks = s.edit->tracks;
    std::vector<std::string> names;
    names.reserve(tracks.size());
    std::size_t at = tracks.size();
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        names.push_back(tracks[i]->name);
        if (tracks[i]->id == track) at = i;
    }
    if (at == tracks.size()) return false;
    for (const StereoPartner& p : find_stereo_partners(names)) {
        if (p.left == at || p.right == at) {
            left = tracks[p.left]->id;
            right = tracks[p.right]->id;
            return true;
        }
    }
    return false;
}

}  // namespace sonora::model
