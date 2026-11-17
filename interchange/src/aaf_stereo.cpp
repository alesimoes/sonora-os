// SPDX-License-Identifier: GPL-3.0-or-later
#include "aaf_stereo.h"

#include "sonora/model/stereo_pair.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace sonora::interchange::aaf_detail {
namespace model = sonora::model;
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

// How the two sides line up. `boundary` is in edit units (what the report
// says); `shift` is in samples (the shared rule's measure).
struct Alignment {
    bool pair = false;
    std::int64_t boundary = 0;  // largest gap between matching clip edges
    std::int64_t shift = 0;     // largest misplacement of the right side's audio
    std::vector<std::pair<std::size_t, std::size_t>> clips;  // component indices, left and right
};

std::int64_t abs64(std::int64_t v) { return v < 0 ? -v : v; }

std::int64_t component_length(const AafComponent& c) {
    if (const auto* a = std::get_if<AafSourceClip>(&c)) return a->length;
    if (const auto* f = std::get_if<AafFiller>(&c)) return f->length;
    return std::get<AafTransition>(c).length;
}

// Edit units to samples. The tolerance is in samples, so the spans move to
// samples instead of the tolerance to edit units: dividing it first rounded
// it to 0 at any edit rate that is not the sample rate.
std::int64_t to_samples(std::int64_t units, const AafRational& rate, std::uint32_t sample_rate) {
    if (rate.num <= 0) return units;
    const std::int64_t n = units * static_cast<std::int64_t>(sample_rate) * rate.den;
    return (n + (n < 0 ? -rate.num / 2 : rate.num / 2)) / rate.num;
}

// The source clips of a slot as spans, with the component index and position
// (edit units) of each; fillers and transitions only advance the position.
struct SlotSpans {
    std::vector<model::StereoSpan> spans;
    std::vector<std::size_t> component;
    std::vector<std::int64_t> position;
};

SlotSpans slot_spans(const AafSlot& s, std::uint32_t sample_rate) {
    SlotSpans out;
    std::int64_t pos = 0;
    for (std::size_t i = 0; i < s.clips.size(); ++i) {
        if (const auto* c = std::get_if<AafSourceClip>(&s.clips[i])) {
            out.spans.push_back({to_samples(pos, s.edit_rate, sample_rate),
                                 to_samples(c->length, s.edit_rate, sample_rate),
                                 to_samples(c->start, s.edit_rate, sample_rate)});
            out.component.push_back(i);
            out.position.push_back(pos);
        }
        pos += component_length(s.clips[i]);
    }
    return out;
}

// Every clip is one channel wide, the clips pair one to one by the shared
// rule (so a filler or transition on one side only does not matter), and at
// least one clip reads a different file on the right (two tracks over the
// same file are a duplicate, not a pair). The folded track uses the left
// side's edges, so the right side's audio is misplaced by the rule's
// `max_misplacement`.
Alignment align_pair(const AafDocument& doc, const AafSlot& l, const AafSlot& r,
                     std::uint32_t sample_rate) {
    Alignment out;
    if (l.channels > 1 || r.channels > 1) return out;
    if (l.edit_rate.num != r.edit_rate.num || l.edit_rate.den != r.edit_rate.den) return out;
    const SlotSpans ls = slot_spans(l, sample_rate), rs = slot_spans(r, sample_rate);
    const model::StereoMatch m = model::match_stereo_spans(ls.spans, rs.spans);
    if (!m.lone_left.empty() || !m.lone_right.empty()) return out;
    bool differs = false;
    for (const auto& [li, ri] : m.pairs) {
        const auto& a = std::get<AafSourceClip>(l.clips[ls.component[li]]);
        const auto& b = std::get<AafSourceClip>(r.clips[rs.component[ri]]);
        if (clip_channels(doc, a) != 1 || clip_channels(doc, b) != 1) return {};
        const AafChannelSource ca = first_channel(a), cb = first_channel(b);
        if (ca.mob_id != cb.mob_id || ca.channel != cb.channel) differs = true;
        const std::int64_t lp = ls.position[li], rp = rs.position[ri];
        out.boundary =
            std::max({out.boundary, abs64(lp - rp), abs64((lp + a.length) - (rp + b.length))});
        out.clips.emplace_back(ls.component[li], rs.component[ri]);
    }
    out.shift = m.max_misplacement;
    out.pair = differs;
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
std::string differences(const AafSlot& l, const AafSlot& r, const Alignment& al) {
    std::string list;
    add_if(list, l.gain_db != r.gain_db || !same_envelope(l.gain_envelope, r.gain_envelope), "fader");
    add_if(list, !hard_split(l, r) && (l.pan != r.pan || !same_envelope(l.pan_envelope, r.pan_envelope)), "pan");
    add_if(list, l.mute != r.mute, "mute");
    add_if(list, l.solo != r.solo, "solo");
    int clips = 0;
    for (const auto& [li, ri] : al.clips) {
        if (clip_differs(std::get<AafSourceClip>(l.clips[li]), std::get<AafSourceClip>(r.clips[ri]))) ++clips;
    }
    add_if(list, clips > 0,
           std::to_string(clips) + (clips == 1 ? " clip" : " clips") +
               " (gain, mute or fades)");
    return list;
}

AafSlot fold(const AafSlot& l, const AafSlot& r, const std::string& name, const Alignment& al) {
    AafSlot s = l;
    s.name = name;
    s.channels = 2;
    if (hard_split(l, r)) s.pan = 0.5;
    for (const auto& [li, ri] : al.clips) {
        auto& a = std::get<AafSourceClip>(s.clips[li]);
        const AafChannelSource left = first_channel(a);
        const AafChannelSource right = first_channel(std::get<AafSourceClip>(r.clips[ri]));
        a.channel_sources = {left, right};
    }
    return s;
}

std::string fold_note(const AafSlot& l, const AafSlot& r, const std::string& name,
                      const Alignment& al) {
    std::string note = "stereo track \"" + name + "\": two mono tracks folded into one";
    if (al.boundary > 0 || al.shift > 0) {
        note += "; the right side's clip edges were up to " + std::to_string(al.boundary) +
                " edit units from the left's (the left's are used, the right's audio shifts by up to " +
                std::to_string(al.shift) + " samples)";
    }
    const std::string diff = differences(l, r, al);
    if (!diff.empty()) note += "; the right side's " + diff + " differ and the left side's are kept";
    return note;
}

// `right_of[i]` is the slot folded into i; `consumed[j]` marks a slot that is
// some left's right side.
struct Plan {
    std::vector<std::size_t> right_of;
    std::vector<bool> consumed;
};

constexpr std::size_t kNone = static_cast<std::size_t>(-1);

void try_fold(const AafDocument& doc, const AafMob& mob, std::size_t li, std::size_t ri,
              std::uint32_t sample_rate, Plan& plan, ConversionReport& report) {
    const AafSlot& l = mob.slots[li];
    const AafSlot& r = mob.slots[ri];
    if (align_pair(doc, l, r, sample_rate).pair) {
        plan.right_of[li] = ri;
        plan.consumed[ri] = true;
        return;
    }
    report.approximated.push_back("tracks \"" + l.name + "\" and \"" + r.name +
                                  "\" look like a stereo pair but their clips differ; left as two mono tracks");
}

}  // namespace

std::vector<AafSlot> fold_stereo_pairs(const AafDocument& doc, const AafMob& mob,
                                       std::uint32_t sample_rate, ConversionReport& report) {
    const std::size_t n = mob.slots.size();
    Plan plan{std::vector<std::size_t>(n, kNone), std::vector<bool>(n, false)};
    std::vector<std::string> names;
    for (const AafSlot& s : mob.slots) names.push_back(s.name);
    // Marked sides pair anywhere in the list and in either order: a track can
    // sit between "Over L" and "Over R".
    for (const model::StereoPartner& p : model::find_stereo_partners(names)) {
        try_fold(doc, mob, p.left, p.right, sample_rate, plan, report);
    }
    // Equal names carry no side, so only neighbours pair.
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const bool free = plan.right_of[i] == kNone && plan.right_of[i + 1] == kNone &&
                          !plan.consumed[i] && !plan.consumed[i + 1];
        std::string stem;
        if (free && names[i] == names[i + 1] &&
            model::stereo_names_pair(names[i], names[i + 1], stem)) {
            try_fold(doc, mob, i, i + 1, sample_rate, plan, report);
        }
    }
    std::vector<AafSlot> out;
    for (std::size_t i = 0; i < n; ++i) {
        if (plan.consumed[i]) continue;
        if (plan.right_of[i] == kNone) {
            out.push_back(mob.slots[i]);
            continue;
        }
        const AafSlot& l = mob.slots[i];
        const AafSlot& r = mob.slots[plan.right_of[i]];
        std::string name;
        model::stereo_names_pair(l.name, r.name, name);
        const Alignment al = align_pair(doc, l, r, sample_rate);
        out.push_back(fold(l, r, name, al));
        report.approximated.push_back(fold_note(l, r, name, al));
    }
    return out;
}

}  // namespace sonora::interchange::aaf_detail
