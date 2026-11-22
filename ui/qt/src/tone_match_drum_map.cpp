// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_drum_map.h"

#include <QString>
#include <QVariantList>

#include "tone_match_view_map.h"

namespace sonora::ui {

using namespace ui_tone_match;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QVariantMap enabled_map(const DrumEnabled& e) {
    QVariantMap m;
    m["chooseFile"] = e.choose_file;
    m["handles"] = e.handles;
    m["suggest"] = e.suggest;
    m["useRegion"] = e.use_region;
    m["classSelect"] = e.class_select;
    m["mixToggle"] = e.mix_toggle;
    m["isolation"] = e.isolation;
    m["backend"] = e.backend;
    m["chooseTrack"] = e.choose_track;
    m["match"] = e.match;
    m["stop"] = e.stop;
    m["goodEnough"] = e.good_enough;
    m["ab"] = e.ab;
    m["apply"] = e.apply;
    m["cancel"] = e.cancel;
    m["openInsertPanel"] = e.open_insert_panel;
    m["close"] = e.close;
    return m;
}

QVariantMap strip_map(const HitStrip& s) {
    QVariantMap m;
    m["title"] = q(s.title);
    m["countText"] = q(s.count_text);
    QVariantList chips;
    for (const auto& c : s.chips) {
        QVariantMap x;
        x["number"] = c.number;
        x["label"] = q(c.label);
        x["used"] = c.used;
        x["reason"] = q(c.reason);
        x["peak"] = q(c.peak);
        chips << x;
    }
    m["chips"] = chips;
    return m;
}

}  // namespace

QVariantMap drum_view_map(const DrumView& v) {
    QVariantMap m;
    m["state"] = QString::fromLatin1(drum_state_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["enabled"] = enabled_map(v.enabled);
    m["cls"] = q(v.cls);
    m["title"] = q(v.title);
    m["sourceText"] = q(v.source_text);
    m["forceMix"] = v.force_mix;
    m["goodEnough"] = v.good_enough;
    m["modeText"] = q(v.mode_text);
    m["isolationNote"] = q(v.isolation_note);
    m["showProgress"] = v.show_progress;
    m["progressText"] = q(v.progress_text);
    m["evaluation"] = v.evaluation;
    m["budget"] = v.budget;
    m["showBadge"] = v.show_badge;
    QVariantMap badge;
    badge["key"] = q(v.badge.key);
    badge["text"] = q(v.badge.text);
    m["badge"] = badge;
    QVariantList notes;
    for (const auto& n : v.tier_notes) notes << q(n);
    m["tierNotes"] = notes;
    QVariantList meters;
    for (const auto& x : v.meters) meters << tone_match_meter_map(x);
    m["meters"] = meters;
    m["withinCount"] = v.within_count;
    m["meterCount"] = static_cast<int>(v.meters.size());
    m["bodyPitchNote"] = q(v.body_pitch_note);
    m["chainTitle"] = q(v.chain_title);
    QVariantList cards;
    for (const auto& c : v.cards) cards << tone_match_card_map(c);
    m["cards"] = cards;
    m["showHits"] = v.show_hits;
    m["referenceHits"] = strip_map(v.reference_hits);
    m["ownerHits"] = strip_map(v.owner_hits);
    m["abNote"] = q(v.ab_note);
    return m;
}

}  // namespace sonora::ui
