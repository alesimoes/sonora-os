// SPDX-License-Identifier: GPL-3.0-or-later
#include "aaf_stereo.h"

#include "sonora/interchange/stereo_names.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <variant>

namespace sonora::interchange::aaf_detail {
namespace {

std::size_t clip_channels(const AafDocument& doc, const AafSourceClip& c) {
    if (!c.channel_sources.empty()) return c.channel_sources.size();
    for (const AafMob& m : doc.mobs) {
        if (m.is_source && m.mob_id == c.mob_id) return m.channels > 0 ? m.channels : 1;
    }
    return 1;
}

AafChannelSource first_channel(const AafSourceClip& c) {
    return c.channel_sources.empty() ? AafChannelSource{c.mob_id, 0} : c.channel_sources[0];
}

bool same_fade(const std::optional<AafFade>& a, const std::optional<AafFade>& b) {
    if (a.has_value() != b.has_value()) return false;
    return !a || (a->length == b->length && a->curve == b->curve);
}

bool same_envelope(const std::optional<AafEnvelope>& a, const std::optional<AafEnvelope>& b) {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    if (a->curve != b->curve || a->points.size() != b->points.size()) return false;
    for (std::size_t i = 0; i < a->points.size(); ++i) {
        if (a->points[i].t != b->points[i].t || a->points[i].value != b->points[i].value) {
            return false;
        }
    }
    return true;
}

// How far apart the two sides are, in edit units.
struct Alignment {
    bool pair = false;
    std::int64_t boundary = 0;  // largest gap between matching clip edges
    std::int64_t shift = 0;     // largest misplacement of the right side's audio
};

std::int64_t abs64(std::int64_t v) { return v < 0 ? -v : v; }

std::int64_t component_length(const AafComponent& c) {
    if (const auto* a = std::get_if<AafSourceClip>(&c)) return a->length;
    if (const auto* f = std::get_if<AafFiller>(&c)) return f->length;
    return std::get<AafTransition>(c).length;
}

// Both sides lay out the same components, every clip is one channel wide, and
// at least one clip reads a different file on the right (two tracks over the
// same file are a duplicate, not a pair). Edges may sit up to `tol` edit units
// apart: the folded track uses the left side's, so the right side's audio is
// misplaced by `shift` (its source start minus its position, against the
// left's), which must also stay within `tol`.
Alignment align_pair(const AafDocument& doc, const AafSlot& l, const AafSlot& r,
                     std::int64_t tol) {
    Alignment out;
    if (l.channels > 1 || r.channels > 1 || l.clips.size() != r.clips.size()) return out;
    if (l.edit_rate.num != r.edit_rate.num || l.edit_rate.den != r.edit_rate.den) return out;
    bool differs = false;
    std::int64_t lpos = 0, rpos = 0;
    for (std::size_t i = 0; i < l.clips.size(); ++i) {
        if (l.clips[i].index() != r.clips[i].index()) return out;
        out.boundary = std::max(out.boundary, abs64(lpos - rpos));
        const auto* a = std::get_if<AafSourceClip>(&l.clips[i]);
        if (a) {
            const auto& b = std::get<AafSourceClip>(r.clips[i]);
            if (clip_channels(doc, *a) != 1 || clip_channels(doc, b) != 1) return out;
            out.shift = std::max(out.shift, abs64((b.start - rpos) - (a->start - lpos)));
            const AafChannelSource ca = first_channel(*a), cb = first_channel(b);
            if (ca.mob_id != cb.mob_id || ca.channel != cb.channel) differs = true;
        }
        lpos += component_length(l.clips[i]);
        rpos += component_length(r.clips[i]);
    }
    out.boundary = std::max(out.boundary, abs64(lpos - rpos));
    out.pair = differs && out.boundary <= tol && out.shift <= tol;
    return out;
}

void add_if(std::string& list, bool differs, const std::string& what) {
    if (!differs) return;
    if (!list.empty()) list += ", ";
    list += what;
}

bool clip_differs(const AafSourceClip& a, const AafSourceClip& b) {
    return a.gain_db != b.gain_db || a.mute != b.mute ||
           !same_envelope(a.gain_envelope, b.gain_envelope) || !same_fade(a.fade_in, b.fade_in) ||
           !same_fade(a.fade_out, b.fade_out);
}

// A stereo track's two sides are panned hard left and hard right; that is
// the pair itself, not a pan to carry over.
bool hard_split(const AafSlot& l, const AafSlot& r) {
    return l.pan && r.pan && *l.pan <= 0.0 && *r.pan >= 1.0 && !l.pan_envelope && !r.pan_envelope;
}

// What the right side had that the folded track does not carry.
std::string differences(const AafSlot& l, const AafSlot& r) {
    std::string list;
    add_if(list, l.gain_db != r.gain_db || !same_envelope(l.gain_envelope, r.gain_envelope), "fader");
    add_if(list, !hard_split(l, r) && (l.pan != r.pan || !same_envelope(l.pan_envelope, r.pan_envelope)), "pan");
    add_if(list, l.mute != r.mute, "mute");
    add_if(list, l.solo != r.solo, "solo");
    int clips = 0;
    for (std::size_t i = 0; i < l.clips.size(); ++i) {
        const auto* a = std::get_if<AafSourceClip>(&l.clips[i]);
        if (a && clip_differs(*a, std::get<AafSourceClip>(r.clips[i]))) ++clips;
    }
    add_if(list, clips > 0,
           std::to_string(clips) + (clips == 1 ? " clip" : " clips") +
               " (gain, mute or fades)");
    return list;
}

AafSlot fold(const AafSlot& l, const AafSlot& r, const std::string& name) {
    AafSlot s = l;
    s.name = name;
    s.channels = 2;
    if (hard_split(l, r)) s.pan = 0.5;
    for (std::size_t i = 0; i < s.clips.size(); ++i) {
        auto* a = std::get_if<AafSourceClip>(&s.clips[i]);
        if (!a) continue;
        const AafChannelSource left = first_channel(*a);
        const AafChannelSource right = first_channel(std::get<AafSourceClip>(r.clips[i]));
        a->channel_sources = {left, right};
    }
    return s;
}

std::string fold_note(const AafSlot& l, const AafSlot& r, const std::string& name,
                      const Alignment& al) {
    std::string note = "stereo track \"" + name + "\": two mono tracks folded into one";
    if (al.boundary > 0) {
        note += "; the right side's clip edges were up to " + std::to_string(al.boundary) +
                " edit units from the left's (the left's are used, the right's audio shifts by up to " +
                std::to_string(al.shift) + ")";
    }
    const std::string diff = differences(l, r);
    if (!diff.empty()) note += "; the right side's " + diff + " differ and the left side's are kept";
    return note;
}

}  // namespace

std::vector<AafSlot> fold_stereo_pairs(const AafDocument& doc, const AafMob& mob,
                                       std::uint32_t sample_rate, ConversionReport& report) {
    std::vector<AafSlot> out;
    for (std::size_t i = 0; i < mob.slots.size(); ++i) {
        if (i + 1 < mob.slots.size()) {
            const AafSlot& l = mob.slots[i];
            const AafSlot& r = mob.slots[i + 1];
            std::string name;
            if (stereo_names_pair(l.name, r.name, name)) {
                const std::int64_t tol = sample_rate == 0 ? 0 : 32 * l.edit_rate.num /
                                                                    (l.edit_rate.den * sample_rate);
                const Alignment al = align_pair(doc, l, r, tol);
                if (al.pair) {
                    out.push_back(fold(l, r, name));
                    report.approximated.push_back(fold_note(l, r, name, al));
                    ++i;
                    continue;
                }
                report.approximated.push_back(
                    "tracks \"" + l.name + "\" and \"" + r.name +
                    "\" look like a stereo pair but their clips differ; left as two mono tracks");
            }
        }
        out.push_back(mob.slots[i]);
    }
    return out;
}

}  // namespace sonora::interchange::aaf_detail
