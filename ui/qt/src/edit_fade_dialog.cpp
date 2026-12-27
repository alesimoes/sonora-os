// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Fades dialog's side of the controller: what the selection would fade,
// the same selection reshaped by the dialog's length, shape and alignment,
// and the removal of what is there. Targets and refusals come from
// edit_fade_plan.cpp, so a key, a drag and the dialog refuse alike.
#include "edit_controller.h"

#include <algorithm>

#include "edit_controller_detail.h"
#include "edit_fade_plan.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

bool EditController::fade_target(FadeTarget& out, std::string& why) const {
    out = FadeTarget{};
    std::vector<TrackFadeTarget> targets;
    if (!collect_fade_targets(targets, why)) return false;
    // The dialog shows one: the first, as the others follow the same settings.
    out = targets.front().target;
    return true;
}

// The dialog's length and alignment turn each target's own length into the
// one that is planned; a zero length keeps the selection's.
bool EditController::apply_fades(const FadeSettings& s, std::string& why) {
    std::vector<TrackFadeTarget> targets;
    if (!collect_fade_targets(targets, why)) return false;
    FadePlan plan;
    note_replaced(targets, plan);
    for (const TrackFadeTarget& t : targets) {
        const FadeTarget& f = t.target;
        Frames len = s.length > 0 ? s.length : f.length;
        Align align = f.align;
        if (f.kind == FadeTarget::Kind::Crossfade) {
            crossfade_shape_ = s.shape;
            // One frame cannot be centred on a cut: it goes after it.
            align = s.align == Align::Centre && len < 2 ? Align::Post : s.align;
            // Before the start of the session there is nothing to crossfade into.
            if (align == Align::Pre) len = std::min(len, f.edge);
        } else if (f.kind == FadeTarget::Kind::Both) {
            fade_shape_ = s.shape;
        } else {
            fade_shape_ = s.shape;
            if (f.kind == FadeTarget::Kind::FadeOut) len = std::min(len, f.edge);
        }
        std::string reason;
        if (plan_fade_target(t, len, align, &s.shape, plan, reason)) continue;
        why = targets.size() > 1 ? t.track + ": " + reason + ". Nothing was faded."
                                 : reason;
        return false;
    }
    return submit_fade_plan(plan, targets.size(), why);
}

bool EditController::remove_fades(std::string& why) {
    std::vector<TrackFadeTarget> targets;
    if (!collect_fade_targets(targets, why)) return false;
    FadePlan plan;
    std::size_t found = 0;
    for (const TrackFadeTarget& t : targets) {
        const FadeTarget& f = t.target;
        if (!f.existing) continue;
        ++found;
        if (f.kind == FadeTarget::Kind::Crossfade) {
            plan.members.push_back(RemoveCrossfade{t.playlist, f.left, f.right});
            continue;
        }
        if (f.kind == FadeTarget::Kind::Both) {
            plan_clip_unfade(t, plan);
            continue;
        }
        std::string reason;
        const FadeEnd end = f.kind == FadeTarget::Kind::FadeIn ? FadeEnd::In : FadeEnd::Out;
        if (!plan_region_fade(f.left, end, 0, nullptr, plan, reason)) {
            why = targets.size() > 1 ? t.track + ": " + reason + ". Nothing was changed."
                                     : reason;
            return false;
        }
    }
    if (found == 0) {
        const FadeTarget& f = targets.front().target;
        if (f.kind == FadeTarget::Kind::Both) {
            why = targets.size() > 1 ? "none of the selected clips has a fade to remove"
                                     : "the selected clip has no fade to remove";
        } else if (targets.size() > 1) {
            why = "there is no fade or crossfade in the selection to remove";
        } else if (f.kind == FadeTarget::Kind::Crossfade) {
            why = "there is no crossfade at this cut";
        } else {
            why = std::string("there is no fade-") +
                  (f.kind == FadeTarget::Kind::FadeIn ? "in" : "out") + " here to remove";
        }
        return false;
    }
    return submit_fade_plan(plan, 0, why);
}

}  // namespace sonora::ui
