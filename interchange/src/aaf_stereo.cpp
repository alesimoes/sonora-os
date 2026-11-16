// SPDX-License-Identifier: GPL-3.0-or-later
#include "aaf_stereo.h"

#include <cstddef>
#include <string>
#include <variant>

namespace sonora::interchange::aaf_detail {
namespace {

bool ends_with(const std::string& s, const std::string& suffix) {
    return s.size() > suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// The name both sides share: equal names, or X.L next to X.R; empty when the
// two names do not say "left and right of one track".
std::string shared_name(const std::string& l, const std::string& r) {
    if (l.empty()) return {};
    if (l == r) return l;
    if (ends_with(l, ".L") && ends_with(r, ".R") &&
        l.compare(0, l.size() - 2, r, 0, r.size() - 2) == 0) {
        return l.substr(0, l.size() - 2);
    }
    return {};
}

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

// Whether two components that are not clips have the same length.
bool same_gap(const AafComponent& a, const AafComponent& b) {
    if (const auto* fa = std::get_if<AafFiller>(&a)) return fa->length == std::get<AafFiller>(b).length;
    return std::get<AafTransition>(a).length == std::get<AafTransition>(b).length;
}

// Both sides lay out the same components at the same lengths and source
// offsets (a region has one offset for both channels), every clip is
// one channel wide, and at least one clip reads from a different channel on
// the right (two tracks over the same file are a duplicate, not a pair).
bool is_pair_layout(const AafDocument& doc, const AafSlot& l, const AafSlot& r) {
    if (l.channels > 1 || r.channels > 1 || l.clips.size() != r.clips.size()) return false;
    if (l.edit_rate.num != r.edit_rate.num || l.edit_rate.den != r.edit_rate.den) return false;
    bool differs = false;
    for (std::size_t i = 0; i < l.clips.size(); ++i) {
        if (l.clips[i].index() != r.clips[i].index()) return false;
        const auto* a = std::get_if<AafSourceClip>(&l.clips[i]);
        if (!a) {
            if (!same_gap(l.clips[i], r.clips[i])) return false;
            continue;
        }
        const auto& b = std::get<AafSourceClip>(r.clips[i]);
        if (a->length != b.length || a->start != b.start || clip_channels(doc, *a) != 1 || clip_channels(doc, b) != 1) {
            return false;
        }
        const AafChannelSource ca = first_channel(*a), cb = first_channel(b);
        if (ca.mob_id != cb.mob_id || ca.channel != cb.channel) differs = true;
    }
    return differs;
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

}  // namespace

std::vector<AafSlot> fold_stereo_pairs(const AafDocument& doc, const AafMob& mob,
                                       ConversionReport& report) {
    std::vector<AafSlot> out;
    for (std::size_t i = 0; i < mob.slots.size(); ++i) {
        if (i + 1 < mob.slots.size()) {
            const AafSlot& l = mob.slots[i];
            const AafSlot& r = mob.slots[i + 1];
            const std::string name = shared_name(l.name, r.name);
            const bool pair = !name.empty() && is_pair_layout(doc, l, r);
            if (!name.empty() && !pair) {
                report.approximated.push_back(
                    "tracks \"" + l.name + "\" and \"" + r.name +
                    "\" look like a stereo pair but their clips differ; left as two mono tracks");
            }
            if (pair) {
                std::string note = "stereo track \"" + name + "\": two mono tracks folded into one";
                const std::string diff = differences(l, r);
                if (!diff.empty()) {
                    note += "; the right side's " + diff + " differ and the left side's are kept";
                }
                report.approximated.push_back(note);
                out.push_back(fold(l, r, name));
                ++i;
                continue;
            }
        }
        out.push_back(mob.slots[i]);
    }
    return out;
}

}  // namespace sonora::interchange::aaf_detail
