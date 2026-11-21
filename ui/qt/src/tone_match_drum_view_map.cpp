// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_drum_view_map.h"

#include <QString>
#include <QVariantList>

namespace sonora::ui {

using namespace ui_tone_match;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString tone_key(Tone t) {
    switch (t) {
    case Tone::Within: return QStringLiteral("within");
    case Tone::Close: return QStringLiteral("close");
    case Tone::Beyond: return QStringLiteral("beyond");
    case Tone::None: break;
    }
    return QStringLiteral("none");
}

QVariantMap enabled_map(const DrumEnabled& e) {
    QVariantMap m;
    m["chooseFile"] = e.choose_file;
    m["handles"] = e.handles;
    m["suggest"] = e.suggest;
    m["useRegion"] = e.use_region;
    m["classSelect"] = e.class_select;
    m["source"] = e.source;
    m["mode"] = e.mode;
    m["print"] = e.print;
    m["isolation"] = e.isolation;
    m["backendStem"] = e.backend_stem;
    m["backendHpss"] = e.backend_hpss;
    m["hits"] = e.hits;
    m["goodEnough"] = e.good_enough;
    m["match"] = e.match;
    m["stop"] = e.stop;
    m["ab"] = e.ab;
    m["apply"] = e.apply;
    m["applyNative"] = e.apply_native;
    m["openInsertPanel"] = e.open_insert_panel;
    m["cancel"] = e.cancel;
    m["close"] = e.close;
    m["help"] = e.help;
    return m;
}

QVariantMap meter_map(const DrumMeterView& m) {
    QVariantMap o;
    o["id"] = q(m.id);
    o["name"] = q(m.name);
    o["tone"] = tone_key(m.tone);
    o["word"] = q(m.word);
    o["residual"] = m.residual;
    o["readout"] = q(m.readout);
    o["tolerance"] = q(m.tolerance);
    o["fill"] = m.fill;
    o["note"] = q(m.note);
    o["bestSoFar"] = m.best_so_far;
    o["greyed"] = m.greyed;
    QVariantList rows;
    for (const auto& r : m.rows) {
        QVariantMap row;
        row["label"] = q(r.label);
        row["readout"] = q(r.residual);
        row["tolerance"] = q(r.tolerance);
        row["tone"] = tone_key(r.tone);
        row["note"] = q(r.note);
        rows << row;
    }
    o["rows"] = rows;
    return o;
}

QVariantMap card_map(const DrumStageCardView& c) {
    QVariantMap o;
    o["role"] = q(c.role);
    o["name"] = q(c.name);
    o["readout1"] = q(c.readout1);
    o["readout2"] = q(c.readout2);
    o["edited"] = c.edited;
    o["ncTag"] = c.nc_tag;
    o["ghost"] = c.ghost;
    o["ghostText"] = q(c.ghost_text);
    o["tooltip"] = q(c.tooltip);
    o["disabled"] = c.disabled;
    o["focusable"] = c.focusable;
    return o;
}

QVariantList mode_list(const std::vector<ModeSegmentView>& modes) {
    QVariantList out;
    for (const auto& s : modes) {
        QVariantMap m;
        m["id"] = q(s.id);
        m["letter"] = q(s.letter);
        m["name"] = q(s.name);
        m["tier"] = q(s.tier);
        m["enabled"] = s.enabled;
        m["selected"] = s.selected;
        out << m;
    }
    return out;
}

QVariantList hit_list(const std::vector<HitChipView>& hits) {
    QVariantList out;
    for (const auto& h : hits) {
        QVariantMap m;
        m["index"] = h.index;
        m["onset"] = h.onset_s;
        m["position"] = h.position;
        m["label"] = q(h.label);
        m["chip"] = h.chip;
        m["used"] = h.used;
        m["playing"] = h.playing;
        m["reason"] = q(h.reason);
        out << m;
    }
    return out;
}

}  // namespace

QVariantMap tone_match_drum_view_map(const DrumView& v) {
    QVariantMap m;
    m["state"] = QString::fromLatin1(drum_state_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["enabled"] = enabled_map(v.enabled);
    m["title"] = q(v.title);
    m["cls"] = q(v.cls);
    m["classCaution"] = v.class_caution;
    m["classHint"] = q(v.class_hint);
    m["referenceName"] = q(v.reference_name);
    m["lengthS"] = v.length_s;
    m["regionConfirmed"] = v.region_confirmed;
    m["regionSuggested"] = v.region_suggested;
    m["regionStart"] = v.region_start_s;
    m["regionEnd"] = v.region_end_s;
    m["regionText"] = q(v.region_text);
    m["sourceText"] = q(v.source_text);
    m["sourceError"] = v.source_error;
    m["modes"] = mode_list(v.modes);
    m["isMix"] = v.is_mix;
    m["detectedText"] = q(v.detected_text);
    m["printVisible"] = v.print_visible;
    m["printText"] = q(v.print_text);
    m["printError"] = v.print_error;
    m["isolationNote"] = q(v.isolation_note);
    m["isolationNoteCaution"] = v.isolation_note_caution;
    m["backendStem"] = v.backend_stem;
    m["stemAvailable"] = v.stem_available;
    m["backendMarked"] = v.backend_marked;
    m["stemName"] = q(v.stem_name);
    m["ncTag"] = v.nc_tag;
    m["usedBackend"] = q(v.used_backend);
    m["hitsAvailable"] = v.hits_available;
    m["hitsNote"] = q(v.hits_note);
    m["hits"] = hit_list(v.hits);
    m["hitCountText"] = q(v.hit_count_text);
    m["hitPreviewAvailable"] = v.hit_preview_available;
    m["showProgress"] = v.show_progress;
    m["progressLabel"] = q(v.progress_label);
    m["progressFraction"] = v.progress_fraction;
    m["goodEnough"] = v.good_enough;
    m["tierText"] = q(v.tier_text);
    QVariantList meters;
    for (const auto& x : v.meters) meters << meter_map(x);
    m["meters"] = meters;
    m["showPitch"] = v.show_pitch;
    m["pitch"] = meter_map(v.pitch);
    QVariantList shape;
    for (const auto& c : v.shape) shape << card_map(c);
    m["shape"] = shape;
    m["timbre"] = card_map(v.timbre);
    m["voice"] = card_map(v.voice);
    m["anyNcTag"] = v.any_nc_tag;
    m["abChoice"] = q(v.ab_choice);
    m["inContext"] = v.in_context;
    m["gainText"] = q(v.gain_text);
    m["abNote"] = q(v.ab_note);
    m["applyNote"] = q(v.apply_note);
    return m;
}

}  // namespace sonora::ui
