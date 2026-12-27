// SPDX-License-Identifier: GPL-3.0-or-later
//
// Planning region fades and crossfades across the selected tracks. A fade
// gesture asks every selected track what it would do, collects the answers
// into one FadePlan and submits that once, so it is one undo step on all of
// them or a refusal that names the track and changes none.
#include "edit_fade_plan.h"

#include <algorithm>

#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

const char* const kAskRange =
    "select a time range across a region's start, its end, or the cut between two regions";

std::string midi_refusal(const TrackEdit& t) {
    return t.name + " is a MIDI track; there are no audio fades on it. Nothing was faded.";
}

}  // namespace

bool EditController::fade_tracks(std::vector<int>& out, std::string& why) const {
    // A selected region lies on its track, and its linked clips on theirs,
    // whatever the range says.
    out.clear();
    if (sel_.region != kNoId) {
        out = selected_region_rows();
    } else {
        out = selected_tracks();
    }
    if (out.empty() || track(out.front()) == nullptr) {
        why = "select a track first";
        return false;
    }
    return true;
}

bool EditController::collect_track_fades(const TrackEdit& t, bool several,
                                         std::vector<TrackFadeTarget>& out,
                                         std::string& why) const {
    const Playlist& p = *active(&t);
    const Frames a = sel_.start, b = sel_.end;
    const auto add = [&](FadeTarget f) {
        TrackFadeTarget x;
        x.target = f;
        x.playlist = p.id;
        x.track = t.name;
        out.push_back(std::move(x));
    };

    // Cuts: two regions that butt, inside the range or at either end of it.
    std::vector<std::size_t> cuts;  // the left region's index
    for (std::size_t i = 0; i + 1 < p.regions.size(); ++i) {
        const Frames cut = p.regions[i].end();
        if (cut == p.regions[i + 1].position && cut >= a && cut <= b) cuts.push_back(i);
    }
    if (!cuts.empty()) {
        // Several cuts share the regions between them, so each crossfade
        // is centred and no longer than the shortest of those regions: two
        // of them can then never meet inside one.
        Frames shared = b - a;
        for (std::size_t i = 1; i < cuts.size(); ++i) {
            if (cuts[i] == cuts[i - 1] + 1) shared = std::min(shared, p.regions[cuts[i]].length);
        }
        shared = std::max<Frames>(shared, 1);
        for (const std::size_t i : cuts) {
            const Region& l = p.regions[i];
            const Region& r = p.regions[i + 1];
            FadeTarget f;
            f.kind = FadeTarget::Kind::Crossfade;
            f.left = l.id;
            f.right = r.id;
            f.edge = l.end();
            if (cuts.size() == 1) {
                f.length = b - a;
                f.align = b == f.edge ? Align::Pre : a == f.edge ? Align::Post : Align::Centre;
            } else {
                f.length = shared;
                f.align = Align::Centre;
            }
            f.shape = crossfade_shape_;
            for (const Crossfade& x : p.crossfades) {
                if (x.left != l.id || x.right != r.id) continue;
                f.existing = true;
                f.shape = x.shape;
            }
            add(f);
        }
        return true;
    }

    std::vector<const Region*> under;
    for (const Region& r : p.regions) {
        if (r.position < b && r.end() > a) under.push_back(&r);
    }
    if (under.empty()) {
        why = "there is no region in the selection on " + t.name +
              "; select from inside a region to its end (or across its start), or a cut";
        return true;
    }
    const std::size_t before = out.size();
    for (const Region* r : under) {
        // The part of the range outside the region is clipped, not an error:
        // reaching past the end of the audio asks for the end's fade.
        const bool has_start = a <= r->position, has_end = b >= r->end();
        const bool past_start = a < r->position, past_end = b > r->end();
        const bool one_side = has_start && has_end && past_start != past_end;
        if (has_start == has_end && !one_side) {
            // Whole or neither end: with one region alone that is the
            // operator's mistake and is named; among several it is just a
            // region this selection has nothing to fade on.
            if (under.size() > 1 || several) continue;
            why = has_start ? "the selection covers the whole of " + named(*r) + " on " + t.name +
                                  "; start it inside the region for a fade-out, end it inside "
                                  "for a fade-in, or select across one edge"
                            : "a fade needs the selection to include " + named(*r) +
                                  "'s start or end on " + t.name + ", or a cut between two regions";
            return false;
        }
        const bool fade_in = one_side ? past_start : has_start;
        FadeTarget f;
        f.kind = fade_in ? FadeTarget::Kind::FadeIn : FadeTarget::Kind::FadeOut;
        f.left = r->id;
        f.edge = fade_in ? r->position : r->end();
        f.length = fade_in ? std::min(b, r->end()) - r->position
                           : r->end() - std::max(a, r->position);
        const Fade& now = fade_in ? r->fade_in : r->fade_out;
        f.existing = now.length > 0;
        f.shape = f.existing ? now.shape : fade_shape_;
        add(f);
    }
    if (out.size() == before) {
        why = "nothing in the selection on " + t.name + " includes a region's start or end, or a cut; " +
              kAskRange;
        return false;
    }
    return true;
}

bool EditController::collect_fade_targets(std::vector<TrackFadeTarget>& out,
                                          std::string& why) const {
    out.clear();
    std::vector<int> tracks;
    if (!fade_tracks(tracks, why)) return false;
    if (sel_.region != kNoId) return collect_clip_fades(out, why);
    if (!sel_.has_range()) {
        why = kAskRange;
        return false;
    }
    const bool several = tracks.size() > 1;
    std::string none;
    for (const int index : tracks) {
        const TrackEdit* t = track(index);
        if (t == nullptr) continue;
        if (t->kind == TrackKind::Midi || active_playlist(t) == nullptr) {   // Instrument too
            why = midi_refusal(*t);
            return false;
        }
        if (several && refuses_frozen(index, "faded", why)) return false;
        const std::size_t before = out.size();
        std::string reason;
        if (!collect_track_fades(*t, several, out, reason)) {
            why = several ? t->name + ": " + reason + ". Nothing was faded." : reason;
            return false;
        }
        if (out.size() == before) none = reason;
    }
    if (out.empty()) {
        why = several ? "there is no region in the selection on any of the " +
                            std::to_string(tracks.size()) + " selected tracks"
                      : none;
        return false;
    }
    return true;
}

bool EditController::plan_region_fade(Id region, FadeEnd end, Frames length, const FadeShape* shape,
                                      FadePlan& plan, std::string& why) const {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), region, &t);
    if (r == nullptr) {
        why = "the region is gone";
        return false;
    }
    const Playlist& p = *active(t);
    const RegionFades f = region_fades(p, *r);
    const bool in = end == FadeEnd::In;
    if (const Crossfade* x = in ? f.in_crossfade : f.out_crossfade) {
        why = crossfaded_refusal(p, *r, *x, in);
        return false;
    }
    const Frames room = r->length - (in ? taken_at_end(*r, f) : taken_at_start(*r, f));
    if (length < 0 || length > room) {
        const char* self = in ? "in" : "out";
        const char* other = in ? "out" : "in";
        why = std::string("a fade-") + self + " that long would run into " + named(*r) +
              "'s fade-" + other;
        const Crossfade* hiding = in ? f.out_crossfade : f.in_crossfade;
        const Frames stored = in ? r->fade_out.length : r->fade_in.length;
        const Frames heard = in ? reach_out(f) : reach_in(f);
        if (hiding != nullptr && length >= 0 && length <= r->length - heard && stored > heard) {
            // The limit is a fade nobody can see: say where it is and how to
            // reach it, rather than name a fade that is not drawn.
            const Region* n = region_on(p, in ? hiding->right : hiding->left);
            why += std::string(", kept under its crossfade with ") +
                   (n ? named(*n) : std::string("its neighbour")) +
                   "; clear the crossfade, then that fade-" + other + ", to make room";
        }
        return false;
    }
    const Fade& now = in ? r->fade_in : r->fade_out;
    // A fade being reshaped in length keeps its curve; a new one takes the
    // last one used; a shape the caller names wins.
    FadeShape curve = now.length > 0 ? now.shape : fade_shape_;
    if (shape != nullptr && length > 0) curve = *shape;
    if (now.length == length && (length == 0 || now.shape == curve)) return true;
    plan.members.push_back(SetFade{p.id, r->id, end, Fade{length, curve}});
    return true;
}

bool EditController::plan_crossfade(const TrackFadeTarget& tt, Frames length, Align align,
                                    const FadeShape* shape, FadePlan& plan,
                                    std::string& why) const {
    const TrackEdit* tr = nullptr;
    const Region* lp = find_region(snapshot(), tt.target.left, &tr);
    const Region* rp = find_region(snapshot(), tt.target.right);
    if (lp == nullptr || rp == nullptr) {
        why = "the region is gone";
        return false;
    }
    const Region& l = *lp;
    const Region& r = *rp;
    const Playlist& p = *active(tr);
    const Frames cut = l.end();
    Crossfade x;
    x.left = l.id;
    x.right = r.id;
    x.length = length;
    x.shape = shape != nullptr ? *shape : crossfade_shape_;
    // Pre and post when the range stops at the cut, as Pro Tools does;
    // otherwise centred on it: the model has no other alignment.
    x.align = align;
    // Short handles shorten it to the audio there is, keeping that
    // placement, as Pro Tools' Adjust Bounds does; the note says why (ADR-0021).
    Frames handle_before = 0, handle_after = 0;
    crossfade_handles(l, r, *snapshot().sources, handle_before, handle_after);
    const Crossfade asked = x;
    if (!fit_crossfade(x, handle_before, handle_after)) {
        why = no_handle_refusal(l, r, x, handle_before, handle_after);
        return false;
    }
    Frames before = 0, after = 0;
    crossfade_extent(x, before, after);
    // Not into the fade at either region's other end. The model refuses
    // two crossfades that meet inside a region but not a crossfade over
    // the region's own fade, which the engine would multiply: two fades
    // at once over the overlap, heard as a dip nobody drew. Refused, not
    // shortened, as the model refuses a missing handle. A fade kept
    // under a crossfade at the other end counts too: clearing that
    // crossfade brings it back, over this one.
    Playlist rest = p;
    rest.crossfades.erase(std::remove_if(rest.crossfades.begin(), rest.crossfades.end(),
                                         [&](const Crossfade& c) {
                                             return std::find(plan.replacing.begin(),
                                                              plan.replacing.end(),
                                                              std::make_pair(c.left, c.right)) !=
                                                    plan.replacing.end();
                                         }),
                          rest.crossfades.end());
    const RegionFades lf = region_fades(rest, l), rf = region_fades(rest, r);
    const bool left = before > l.length - taken_at_start(l, lf);
    if (left || after > r.length - taken_at_end(r, rf)) {
        const Region& n = left ? l : r;
        const Crossfade* other = left ? lf.in_crossfade : rf.out_crossfade;
        const Frames heard = left ? reach_in(lf) : reach_out(rf);
        const Frames stored = left ? l.fade_in.length : r.fade_out.length;
        const std::string fade = named(n) + "'s fade-" + (left ? "in" : "out");
        const char* end = left ? "start" : "end";
        if (other != nullptr && stored > heard &&
            (left ? before <= l.length - heard : after <= r.length - heard)) {
            // The limit is a fade nobody can see: say where it is.
            const Region* m = region_on(p, left ? other->left : other->right);
            why = "the crossfade would overlap " + fade + ", kept under its crossfade with " +
                  (m ? named(*m) : std::string("its neighbour")) +
                  "; clear that crossfade, then that fade-" + (left ? "in" : "out") +
                  ", or select less of " + named(n);
        } else {
            why = "the crossfade would overlap " +
                  (other != nullptr ? "the crossfade at " + named(n) + "'s " + end : fade) +
                  "; shorten that first, or select less of " + named(n);
        }
        return false;
    }
    if (!(x == asked)) {
        const std::string note = shortened_note(l, r, asked, x, handle_before, handle_after);
        plan.note += (plan.note.empty() || note.empty() ? "" : "; ") + note;
    }
    // The fades at the cut go with the crossfade, as in Pro Tools: kept
    // under it, nobody can see them, yet they come back on Clear. Members of
    // the same plan, so one undo brings them back.
    if (l.fade_out.length > 0) plan.members.push_back(SetFade{p.id, l.id, FadeEnd::Out, Fade{}});
    if (r.fade_in.length > 0) plan.members.push_back(SetFade{p.id, r.id, FadeEnd::In, Fade{}});
    plan.members.push_back(SetCrossfade{p.id, x});
    plan.from = cut - before;
    plan.to = cut + after;
    return true;
}

bool EditController::plan_fade_target(const TrackFadeTarget& tt, Frames length, Align align,
                                      const FadeShape* shape, FadePlan& plan,
                                      std::string& why) const {
    const FadeTarget& f = tt.target;
    if (f.kind == FadeTarget::Kind::Both) return plan_clip_fades(f.left, length, shape, plan, why);
    if (f.kind == FadeTarget::Kind::Crossfade) return plan_crossfade(tt, length, align, shape, plan, why);
    const bool in = f.kind == FadeTarget::Kind::FadeIn;
    plan.from = in ? f.edge : f.edge - length;
    plan.to = plan.from + length;
    return plan_region_fade(f.left, in ? FadeEnd::In : FadeEnd::Out, length, shape, plan, why);
}

bool EditController::submit_fade_plan(FadePlan& plan, std::size_t targets, std::string& why) {
    if (!plan.members.empty()) {
        const bool fades = plan.clips || targets > 1;
        const bool ok = plan.members.size() == 1
                            ? submit(to_operation(plan.members.front()), why)
                            : submit_compound(std::move(plan.members),
                                              fades ? "Fades" : "Crossfade",
                                              fades ? "faded" : "crossfaded", why);
        if (!ok) return false;
    }
    if (plan.clips) {
        why.clear();
        if (plan.shortened > 0) {
            why = std::to_string(plan.shortened) +
                  (plan.shortened == 1 ? " clip is too short for that length; its fades were "
                                       : " clips are too short for that length; their fades were ") +
                  "shortened to fit";
        }
        return true;
    }
    if (targets > 0) {
        sel_.region = kNoId;
        if (targets == 1) {
            sel_.start = sel_.insertion = plan.from;
            sel_.end = plan.to;
        }
    }
    // A gesture that redraws the selection also says what it did, or nothing.
    if (targets > 0 || !plan.note.empty()) why = plan.note;
    return true;
}

}  // namespace sonora::ui
