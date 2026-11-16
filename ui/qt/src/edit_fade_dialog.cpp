// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Fades dialog's side of the controller: what the selection would fade,
// the same selection reshaped by the dialog's length, shape and alignment,
// and the removal of what is there. The checks themselves stay in
// fade_selection (edit_fades.cpp), so a key, a drag and the dialog refuse alike.
#include "edit_controller.h"

#include <algorithm>

#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {
const char* const kAskRange =
    "select a time range across a region's start, its end, or the cut between two regions";
}

bool EditController::fade_target(FadeTarget& out, std::string& why) const {
    out = FadeTarget{};
    if (refuse_several("Fades", why)) return false;
    const TrackEdit* t = track(sel_.track);
    if (t == nullptr) {
        why = "select a track first";
        return false;
    }
    if (!sel_.has_range()) {
        why = kAskRange;
        return false;
    }
    const Playlist& p = *active(t);
    const Frames a = sel_.start, b = sel_.end;
    std::vector<std::size_t> cuts;
    for (std::size_t i = 0; i + 1 < p.regions.size(); ++i) {
        const Frames cut = p.regions[i].end();
        if (cut == p.regions[i + 1].position && cut >= a && cut <= b) cuts.push_back(i);
    }
    if (cuts.size() > 1) {
        why = "the selection crosses " + std::to_string(cuts.size()) + " cuts; select across one";
        return false;
    }
    if (cuts.size() == 1) {
        const Region& l = p.regions[cuts[0]];
        const Region& r = p.regions[cuts[0] + 1];
        out.kind = FadeTarget::Kind::Crossfade;
        out.left = l.id;
        out.right = r.id;
        out.edge = l.end();
        out.length = b - a;
        out.align = b == out.edge ? Align::Pre : a == out.edge ? Align::Post : Align::Centre;
        out.shape = crossfade_shape_;
        for (const Crossfade& x : p.crossfades) {
            if (x.left != l.id || x.right != r.id) continue;
            out.existing = true;
            out.shape = x.shape;
        }
        return true;
    }
    std::vector<const Region*> under;
    for (const Region& r : p.regions) {
        if (r.position < b && r.end() > a) under.push_back(&r);
    }
    if (under.size() != 1) {
        why = under.empty() ? "there is no region in the selection on " + t->name : kAskRange;
        return false;
    }
    const Region& r = *under[0];
    const bool start = a <= r.position, end = b >= r.end();
    if (start == end) {
        why = kAskRange;
        return false;
    }
    out.kind = start ? FadeTarget::Kind::FadeIn : FadeTarget::Kind::FadeOut;
    out.left = r.id;
    out.edge = start ? r.position : r.end();
    out.length = start ? b - r.position : r.end() - a;
    const Fade& now = start ? r.fade_in : r.fade_out;
    out.existing = now.length > 0;
    out.shape = out.existing ? now.shape : fade_shape_;
    return true;
}

bool EditController::apply_fades(const FadeSettings& s, std::string& why) {
    FadeTarget target;
    if (!fade_target(target, why)) return false;
    const Selection before = sel_;
    const Frames len = s.length > 0 ? s.length : target.length;
    Frames a = target.edge, b = target.edge;
    switch (target.kind) {
        case FadeTarget::Kind::FadeIn:
            b = a + len;
            fade_shape_ = s.shape;
            break;
        case FadeTarget::Kind::FadeOut:
            a = std::max<Frames>(0, b - len);
            fade_shape_ = s.shape;
            break;
        case FadeTarget::Kind::Crossfade: {
            crossfade_shape_ = s.shape;
            // One frame cannot be centred on a cut: it goes after it.
            const Align align = s.align == Align::Centre && len < 2 ? Align::Post : s.align;
            if (align == Align::Pre) {
                a = std::max<Frames>(0, target.edge - len);
            } else if (align == Align::Post) {
                b = target.edge + len;
            } else {
                a = std::max<Frames>(0, target.edge - len / 2);
                b = a + len;
            }
            break;
        }
        case FadeTarget::Kind::None: break;
    }
    select_span(before.track, before.tracks, a, b);
    if (!fade_selection(why) || !reshape_fade(target, s.shape, why)) {
        sel_ = before;
        return false;
    }
    return true;
}

// A fade that was already there keeps its curve when only its length moves
// (set_region_fade); the dialog says what shape it wants, so it gets it.
bool EditController::reshape_fade(const FadeTarget& t, FadeShape shape, std::string& why) {
    if (t.kind == FadeTarget::Kind::Crossfade) return true;
    const TrackEdit* tr = nullptr;
    const Region* r = find_region(snapshot(), t.left, &tr);
    if (r == nullptr) return true;
    const bool in = t.kind == FadeTarget::Kind::FadeIn;
    const Fade& now = in ? r->fade_in : r->fade_out;
    if (now.length == 0 || now.shape == shape) return true;
    return submit(SetFade{active(tr)->id, r->id, in ? FadeEnd::In : FadeEnd::Out,
                          Fade{now.length, shape}},
                  why);
}

bool EditController::remove_fades(std::string& why) {
    FadeTarget target;
    if (!fade_target(target, why)) return false;
    const Playlist& p = *active(track(sel_.track));
    if (target.kind == FadeTarget::Kind::Crossfade) {
        if (!target.existing) {
            why = "there is no crossfade at this cut";
            return false;
        }
        return submit(RemoveCrossfade{p.id, target.left, target.right}, why);
    }
    const bool in = target.kind == FadeTarget::Kind::FadeIn;
    if (!target.existing) {
        why = std::string("there is no fade-") + (in ? "in" : "out") + " here to remove";
        return false;
    }
    return set_region_fade(target.left, in ? FadeEnd::In : FadeEnd::Out, 0, why);
}

}  // namespace sonora::ui
