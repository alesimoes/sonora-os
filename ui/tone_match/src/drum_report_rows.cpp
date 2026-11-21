// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_report_rows.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <iterator>


namespace sonora::ui_tone_match {

namespace {

using analyze::FeatureRow;
using analyze::InstrumentClass;

struct GroupInfo {
    const char* id;
    const char* name;
};

constexpr GroupInfo kGroups[] = {
    {"attack", "Attack"},    {"body", "Body"},      {"sub", "Sub"},
    {"click_wires", "Click / wires"}, {"ring", "Ring"},  {"decay", "Decay"},
    {"spectrum", "Spectrum"}, {"saturation", "Saturation"}, {"esr", "Waveform error"},
};

const char* group_name(const std::string& id) {
    for (const auto& g : kGroups)
        if (id == g.id) return g.name;
    return nullptr;
}

bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }

std::string sentence(std::string s) {
    std::replace(s.begin(), s.end(), '_', ' ');
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

// Rows of the other class are not drawn (spec 4.1).
bool in_class(const std::string& group, const std::string& row, InstrumentClass cls) {
    if (cls == InstrumentClass::Kick) return group != "ring" && !starts(row, "wires");
    return group != "sub" && !starts(row, "click");
}

std::string number(double v, const std::string& unit) {
    char b[64];
    const bool fine = unit == "ratio" || std::fabs(v) < 0.1;
    std::snprintf(b, sizeof b, fine ? "%.2f" : "%.1f", v);
    std::string s = b;
    if (!unit.empty() && unit != "ratio") s += " " + unit;
    return s;
}

Tone tone_of_row(const FeatureRow& r) {
    if (r.passed) return Tone::Within;
    if (!(r.gate > 0.0f)) return Tone::Beyond;
    return r.residual <= 2.0f * r.gate ? Tone::Close : Tone::Beyond;
}

int rank(Tone t) {
    switch (t) {
    case Tone::Beyond: return 3;
    case Tone::Close: return 2;
    case Tone::Within: return 1;
    case Tone::None: return 0;
    }
    return 0;
}

double fill_of(const FeatureRow& r) {
    if (!(r.gate > 0.0f)) return r.passed ? 0.0 : 1.0;
    return std::clamp(double(std::fabs(r.residual)) / (2.0 * double(r.gate)), 0.0, 1.0);
}

DrumRowView row_view(const FeatureRow& r, Tone tone) {
    DrumRowView v;
    v.label = drum_row_label(r.name);
    v.residual = number(r.residual, r.unit);
    v.tolerance = r.gate > 0.0f ? number(r.gate, r.unit) : std::string("-");
    v.tone = tone;
    v.note = r.reason;
    return v;
}

DrumMeterView empty_group(const std::string& id, const std::string& name, bool best, bool greyed) {
    DrumMeterView m;
    m.id = id;
    m.name = name;
    m.readout = "not measured";
    m.best_so_far = best;
    m.greyed = greyed;
    return m;
}

std::vector<std::string> class_groups(InstrumentClass cls) {
    if (cls == InstrumentClass::Snare)
        return {"attack", "body", "click_wires", "ring", "decay", "spectrum", "saturation"};
    return {"attack", "body", "sub", "click_wires", "decay", "spectrum", "saturation"};
}

void fold_row(DrumMeterView& m, const FeatureRow& r, Tone tone) {
    const bool worse = rank(tone) > rank(m.tone);
    m.rows.push_back(row_view(r, tone));
    if (m.rows.size() == 1 || worse) {
        m.tone = tone;
        m.word = tone_word(tone);
        m.readout = number(r.residual, r.unit);
        m.tolerance = r.gate > 0.0f ? number(r.gate, r.unit) : std::string("-");
        m.fill = fill_of(r);
        m.note = r.reason;
    }
}

DrumMeterView pitch_view(const FeatureRow& r, bool has_voice, bool best, bool greyed) {
    DrumMeterView m = empty_group("body_f0", "Body pitch", best, greyed);
    m.readout = number(r.residual, r.unit);
    m.rows.push_back(row_view(r, Tone::None));
    if (!has_voice) {
        // A known limit of the stages: a word, no colour, no meter (spec 4.2).
        m.residual = true;
        m.word = "RESIDUAL";
        m.tolerance = "-";
        m.note = r.reason.empty() ? "Only the Voice stage can reach it." : r.reason;
        m.rows.front().tone = Tone::None;
        return m;
    }
    const Tone t = tone_of_row(r);
    m.tone = t;
    m.word = tone_word(t);
    m.tolerance = r.gate > 0.0f ? number(r.gate, r.unit) : std::string("-");
    m.fill = fill_of(r);
    m.note = r.reason;
    m.rows.front().tone = t;
    return m;
}

}  // namespace

bool is_body_pitch(const std::string& n) { return n == "body_f0" || n == "f0" || starts(n, "body_f0"); }

std::string drum_group_id(const std::string& n) {
    if (starts(n, "attack")) return "attack";
    if (starts(n, "body")) return "body";
    if (starts(n, "sub")) return "sub";
    if (starts(n, "click") || starts(n, "wires")) return "click_wires";
    if (starts(n, "ring")) return "ring";
    if (starts(n, "decay")) return "decay";
    if (starts(n, "spectrum") || starts(n, "hit_spectrum")) return "spectrum";
    if (starts(n, "saturation") || starts(n, "crest") || starts(n, "h2") || starts(n, "harmonic")) return "saturation";
    if (starts(n, "esr") || starts(n, "capture_esr")) return "esr";
    return n;  // its own group
}

std::string drum_row_label(const std::string& n) {
    static const std::pair<const char*, const char*> known[] = {
        {"attack_rise", "Rise 10-90 %"},     {"attack_prominence", "Prominence"},
        {"body_level", "Body level"},        {"sub_level", "Sub level 30-60 Hz"},
        {"click_level", "Click level"},      {"wires_level", "Wires level"},
        {"wires_flatness", "Wires flatness"}, {"ring_level", "Ring level"},
        {"decay_t20", "T-20 decay"},         {"spectrum", "Spectrum 1/12 oct"},
        {"saturation_crest", "Crest"},       {"saturation_h23", "Harmonics H2 and H3"},
        {"body_f0", "Body pitch"},           {"esr", "ESR, held-out hits"},
    };
    for (const auto& k : known)
        if (n == k.first) return k.second;
    return sentence(n);
}

DrumMeters build_drum_meters(const std::vector<FeatureRow>& rows, InstrumentClass cls, bool has_voice,
                             bool best_so_far, bool greyed) {
    DrumMeters out;
    for (const auto& id : class_groups(cls)) out.groups.push_back(empty_group(id, group_name(id), best_so_far, greyed));
    for (const FeatureRow& r : rows) {
        if (is_body_pitch(r.name)) {
            out.pitch = pitch_view(r, has_voice, best_so_far, greyed);
            out.has_pitch = true;
            continue;
        }
        const std::string gid = drum_group_id(r.name);
        if (!in_class(gid, r.name, cls)) continue;
        auto it = std::find_if(out.groups.begin(), out.groups.end(), [&](const DrumMeterView& m) { return m.id == gid; });
        if (it == out.groups.end()) {
            const char* known = group_name(gid);
            out.groups.push_back(empty_group(gid, known ? known : sentence(gid), best_so_far, greyed));
            it = std::prev(out.groups.end());
        }
        fold_row(*it, r, tone_of_row(r));
    }
    return out;
}

DrumMeters build_live_meters(const std::vector<std::pair<std::string, float>>& scores, InstrumentClass cls) {
    DrumMeters out;
    for (const auto& id : class_groups(cls)) out.groups.push_back(empty_group(id, group_name(id), true, false));
    for (const auto& s : scores) {
        const std::string gid = drum_group_id(s.first);
        for (auto& g : out.groups) {
            if (g.id != gid || !std::isfinite(s.second)) continue;
            char b[48];
            std::snprintf(b, sizeof b, "%.2f", double(s.second));
            g.readout = b;
        }
    }
    return out;
}

int count_drum_not_within(const std::vector<DrumMeterView>& groups) {
    int n = 0;
    for (const auto& g : groups) n += (g.tone == Tone::Close || g.tone == Tone::Beyond) ? 1 : 0;
    return n;
}

std::string drum_tier_text(const analyze::TonematchDrumReport& r) {
    using sonora::tonematch::Mode;
    using sonora::tonematch::Tier;
    const char* letter = r.fit.mode == Mode::Capture ? " (C)" : r.fit.mode == Mode::Isolated ? " (S)" : " (M)";
    switch (r.fit.tier) {
    case Tier::Exact: return std::string("Exact capture") + letter;
    case Tier::Matched: return std::string("Matched") + letter;
    case Tier::Approximate: return std::string("Approximate") + letter;
    case Tier::NotReached: return "Not reached";
    }
    return "Not reached";
}

}  // namespace sonora::ui_tone_match
