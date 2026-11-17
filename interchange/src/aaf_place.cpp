// SPDX-License-Identifier: GPL-3.0-or-later
#include "aaf_place.h"

#include <algorithm>

#include "aaf_map_util.h"
#include "aaf_mix.h"

namespace sonora::interchange::aaf_detail {

using model::Frames;

bool FadePlacer::place_crossfades(const AafSlot& slot, const std::string& label, model::Playlist& pl,
                      SlotState& st) {
    model::SourcePool pool;
    pool.sources = sources_;
    for (std::size_t i = 0; i < slot.clips.size(); ++i) {
        const auto* t = std::get_if<AafTransition>(&slot.clips[i]);
        if (!t) continue;
        const std::string what = label + " transition " + std::to_string(i);
        if (t->length < 0 || t->cut_point < 0 || t->cut_point > t->length) {
            error_ = what + ": its length or cut point is out of range";
            return false;
        }
        if (i == 0 || i + 1 >= slot.clips.size()) {
            report_.dropped.push_back(what + ": no clip on both sides; no crossfade");
            continue;
        }
        const std::int64_t before_u = t->cut_point, after_u = t->length - t->cut_point;
        if (before_u > length_of(slot.clips[i - 1]) || after_u > length_of(slot.clips[i + 1])) {
            error_ = what + ": overlapping clips: the transition is longer than a clip it joins";
            return false;
        }
        if (!st.placed[i - 1].is_region || !st.placed[i + 1].is_region) {
            report_.dropped.push_back(what + ": a neighbour is a gap; no crossfade");
            continue;
        }
        if (t->length == 0) continue;
        if (!add_crossfade(slot, what, pl, st, st.placed[i - 1].region,
                           st.placed[i + 1].region, before_u, after_u, pool, t->curve)) {
            return false;
        }
    }
    return true;
}

// False only for an error; a crossfade that cannot be placed is a report line.
bool FadePlacer::add_crossfade(const AafSlot& slot, const std::string& what, model::Playlist& pl,
                   SlotState& st, std::size_t li, std::size_t ri, std::int64_t before_u,
                   std::int64_t after_u, const model::SourcePool& pool, AafCurve curve) {
    bool ok = true;
    const Frames before = conv(before_u, slot.edit_rate, what + " before the cut", ok);
    const Frames after = conv(after_u, slot.edit_rate, what + " after the cut", ok);
    if (!ok) return false;
    const model::Region& l = pl.regions[li];
    const model::Region& r = pl.regions[ri];
    if (l.end() != r.position) {
        report_.dropped.push_back(what + ": the clips do not butt after rounding");
        return true;
    }
    model::Crossfade x;
    x.left = l.id;
    x.right = r.id;
    x.length = before + after;
    x.shape = fade_shape(curve, true, what, report_);
    if (x.length <= 0) return true;
    if (before == 0) {
        x.align = model::Align::Post;
    } else if (after == 0) {
        x.align = model::Align::Pre;
    } else if (before != x.length / 2) {
        report_.approximated.push_back(what + ": the cut is not central; it is centred");
    }
    Frames hb = 0, ha = 0;
    model::crossfade_handles(l, r, pool, hb, ha);
    const Frames want = x.length;
    const model::Align planned = x.align;
    if (!model::fit_crossfade(x, hb, ha)) {
        report_.dropped.push_back(what + ": the clips have no spare source for a crossfade");
        return true;
    }
    Frames xb = 0, xa = 0;
    model::crossfade_extent(x, xb, xa);
    if (xb > l.length || xa > r.length ||
        (st.in_x[li] >= 0 && st.in_x[li] + xb > l.length)) {
        report_.dropped.push_back(what + ": its ends would meet inside a clip; no crossfade");
        return true;
    }
    if (x.align != planned) {
        report_.approximated.push_back(what + ": no source handle on one side; the crossfade is moved to the other");
    }
    if (x.length != want) {
        report_.approximated.push_back(what + ": crossfade shortened from " +
                                       std::to_string(want) + " to " + std::to_string(x.length) +
                                       " frames to fit the source handles");
    }
    st.out_x[li] = xb;
    st.in_x[ri] = xa;
    pl.crossfades.push_back(x);
    return true;
}

bool FadePlacer::place_fades(const AafSlot& slot, model::Playlist& pl, SlotState& st) {
    for (std::size_t i = 0; i < slot.clips.size(); ++i) {
        const auto* clip = std::get_if<AafSourceClip>(&slot.clips[i]);
        if (!clip || !st.placed[i].is_region) continue;
        const std::size_t idx = st.placed[i].region;
        model::Region& r = pl.regions[idx];
        const std::string what = "clip fade at " + std::to_string(r.position);
        bool ok = true;
        const bool in_x = st.in_x[idx] >= 0, out_x = st.out_x[idx] >= 0;
        if (clip->fade_in) {
            if (in_x) {
                report_.approximated.push_back(what + ": fade-in replaced by the crossfade");
            } else {
                r.fade_in.length = conv(clip->fade_in->length, slot.edit_rate, what + " in", ok);
                r.fade_in.shape = fade_shape(clip->fade_in->curve, false, what + " in", report_);
            }
        }
        if (clip->fade_out) {
            if (out_x) {
                report_.approximated.push_back(what + ": fade-out replaced by the crossfade");
            } else {
                r.fade_out.length =
                    conv(clip->fade_out->length, slot.edit_rate, what + " out", ok);
                r.fade_out.shape = fade_shape(clip->fade_out->curve, false, what + " out", report_);
            }
        }
        if (!ok) return false;
        clamp_fades(r, std::max<Frames>(0, st.in_x[idx]), std::max<Frames>(0, st.out_x[idx]),
                    what);
    }
    return true;
}

// A fade is what is heard at an end unless a crossfade is there; the two
// ends must not meet inside the region (model heard_problem).
void FadePlacer::clamp_fades(model::Region& r, Frames in_x, Frames out_x, const std::string& what) {
    const Frames in0 = r.fade_in.length, out0 = r.fade_out.length;
    r.fade_in.length = std::max<Frames>(0, std::min(in0, r.length - out_x));
    r.fade_out.length = std::max<Frames>(0, std::min(out0, r.length - std::max(in_x, r.fade_in.length)));
    if (in0 != r.fade_in.length || out0 != r.fade_out.length) {
        report_.approximated.push_back(what + ": fades shortened to fit the clip");
    }
}
}  // namespace sonora::interchange::aaf_detail
