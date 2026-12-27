// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fades on whole clips: with one clip or several picked ones selected, each
// gets a fade in and a fade out of the same length and curve, in one undo
// step. An end that is crossfaded with a neighbour is left to its crossfade.
#include <algorithm>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "edit_fade_plan.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

// The length a clip without fades is offered: 10 ms, enough to end a click
// and too short to hear as a fade.
constexpr Frames kClipFadeDivisor = 100;

}  // namespace

bool EditController::collect_clip_fades(std::vector<TrackFadeTarget>& out, std::string& why) const {
    const std::vector<Id> clips =
        many_picked() ? live_picks(sel_) : std::vector<Id>{sel_.region};
    for (const Id id : clips) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        if (r == nullptr) {
            why = "the selected region is gone; nothing was faded";
            return false;
        }
        if (refuses_frozen(track_index(snapshot(), t->id), "faded", why)) return false;
        const RegionFades f = region_fades(*active(t), *r);
        if (f.in_crossfade != nullptr && f.out_crossfade != nullptr) continue;
        const bool in = f.in_crossfade == nullptr && r->fade_in.length > 0;
        const bool out_fade = f.out_crossfade == nullptr && r->fade_out.length > 0;
        TrackFadeTarget x;
        x.target.kind = FadeTarget::Kind::Both;
        x.target.left = r->id;
        x.target.edge = r->position;
        x.target.existing = in || out_fade;
        x.target.length = in ? r->fade_in.length
                             : out_fade ? r->fade_out.length
                                        : std::max<Frames>(1, snapshot().settings.sample_rate /
                                                                  kClipFadeDivisor);
        x.target.shape = in ? r->fade_in.shape : out_fade ? r->fade_out.shape : fade_shape_;
        x.playlist = active(t)->id;
        x.track = t->name;
        out.push_back(std::move(x));
    }
    if (out.empty()) {
        why = "both ends are crossfaded with the neighbours; select across a cut and fade the "
              "selection to change its crossfade";
        return false;
    }
    return true;
}

bool EditController::plan_clip_fades(Id region, Frames length, const FadeShape* shape,
                                     FadePlan& plan, std::string& why) const {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), region, &t);
    if (r == nullptr) {
        why = "the region is gone";
        return false;
    }
    const Playlist& p = *active(t);
    const RegionFades f = region_fades(p, *r);
    const bool in = f.in_crossfade == nullptr, out = f.out_crossfade == nullptr;
    const Frames room = r->length - (in ? 0 : taken_at_start(*r, f)) - (out ? 0 : taken_at_end(*r, f));
    // Both ends share the clip, so neither fade runs into the other.
    const Frames fits = std::min(length, room / (in && out ? 2 : 1));
    if (fits < 1) {
        why = named(*r) + " has no room for a fade";
        return false;
    }
    const auto curve = [&](const Fade& now) {
        return shape != nullptr ? *shape : now.length > 0 ? now.shape : fade_shape_;
    };
    const Fade to_in{fits, curve(r->fade_in)}, to_out{fits, curve(r->fade_out)};
    std::vector<Member> ops;
    if (in && !(to_in == r->fade_in)) ops.push_back(SetFade{p.id, r->id, FadeEnd::In, to_in});
    if (out && !(to_out == r->fade_out)) ops.push_back(SetFade{p.id, r->id, FadeEnd::Out, to_out});
    // Each is checked against the other as it then stands: a fade out that
    // gets shorter goes first, to make room for a fade in that gets longer.
    if (ops.size() == 2 && fits > r->fade_in.length && fits < r->fade_out.length) {
        std::swap(ops[0], ops[1]);
    }
    for (Member& op : ops) plan.members.push_back(std::move(op));
    if (fits < length) ++plan.shortened;
    plan.clips = true;
    return true;
}

void EditController::plan_clip_unfade(const TrackFadeTarget& t, FadePlan& plan) const {
    const TrackEdit* on = nullptr;
    const Region* r = find_region(snapshot(), t.target.left, &on);
    if (r == nullptr) return;
    const RegionFades f = region_fades(*active(on), *r);
    if (f.in_crossfade == nullptr && r->fade_in.length > 0) {
        plan.members.push_back(SetFade{t.playlist, r->id, FadeEnd::In, Fade{}});
    }
    if (f.out_crossfade == nullptr && r->fade_out.length > 0) {
        plan.members.push_back(SetFade{t.playlist, r->id, FadeEnd::Out, Fade{}});
    }
    plan.clips = true;
}

}  // namespace sonora::ui
