// SPDX-License-Identifier: GPL-3.0-or-later
#include "vocal_glue_view_map.h"

#include <QString>
#include <QStringList>

#include "sonora/ui_tone_match/tone_match_chain.h"
#include "sonora/ui_vocal_glue/harmony_model.h"
#include "sonora/ui_vocal_glue/seat_blocks.h"

namespace sonora::ui {

using namespace ui_vocal_glue;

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

QVariantMap seat_enabled(const SeatEnabled& e) {
    QVariantMap m;
    m["chooseTrack"] = e.choose_track;
    m["analyse"] = e.analyse;
    m["stop"] = e.stop;
    m["chooseReference"] = e.choose_reference;
    m["isolation"] = e.isolation;
    m["suggest"] = e.suggest;
    m["useRegion"] = e.use_region;
    m["handles"] = e.handles;
    m["edit"] = e.edit;
    m["ab"] = e.ab;
    m["apply"] = e.apply;
    m["cancel"] = e.cancel;
    m["openInsertPanel"] = e.open_insert_panel;
    m["close"] = e.close;
    m["help"] = e.help;
    return m;
}

QVariantMap feature_map(const FeatureRowView& r) {
    QVariantMap m;
    m["field"] = q(r.field);
    m["name"] = q(r.name);
    m["tone"] = tone_key(r.tone);
    m["word"] = q(r.word);
    m["readout"] = q(r.readout);
    m["target"] = q(r.target);
    m["fill"] = r.fill;
    m["note"] = q(r.note);
    m["rule"] = q(r.rule);
    m["judged"] = r.judged;
    return m;
}

QVariantMap block_map(const BlockView& b) {
    QVariantMap m;
    m["id"] = q(b.id);
    m["name"] = q(b.name);
    m["target"] = q(b.target);
    m["summary"] = q(b.summary);
    m["checked"] = b.checked;
    m["enabled"] = b.enabled;
    m["edited"] = b.edited;
    m["optional"] = b.optional;
    m["editable"] = b.editable;
    m["note"] = q(b.note);
    return m;
}

QVariantMap group_map(const GroupView& g) {
    QVariantMap m;
    m["id"] = q(g.id);
    m["title"] = q(g.title);
    m["checked"] = g.checked;
    m["partial"] = g.partial;
    m["enabled"] = g.enabled;
    m["note"] = q(g.note);
    QVariantList blocks;
    for (const auto& b : g.blocks) blocks << block_map(b);
    m["blocks"] = blocks;
    return m;
}

QVariantMap harmony_enabled(const HarmonyEnabled& e) {
    QVariantMap m;
    m["chooseTrack"] = e.choose_track;
    m["detectKey"] = e.detect_key;
    m["keyControls"] = e.key_controls;
    m["confirm"] = e.confirm;
    m["useDetected"] = e.use_detected;
    m["presets"] = e.presets;
    m["voices"] = e.voices;
    m["addVoice"] = e.add_voice;
    m["render"] = e.render;
    m["cancel"] = e.cancel;
    m["preview"] = e.preview;
    m["addTracks"] = e.add_tracks;
    m["openFolder"] = e.open_folder;
    m["close"] = e.close;
    m["help"] = e.help;
    return m;
}

QVariantMap voice_map(const VoiceRowView& r) {
    QVariantMap m;
    m["index"] = r.index;
    m["use"] = r.use;
    m["degree"] = r.degree;
    m["intervalText"] = q(r.interval_text);
    m["level"] = r.level_db;
    m["levelText"] = q(r.level_text);
    m["pan"] = r.pan;
    m["panText"] = q(r.pan_text);
    m["timing"] = r.timing_ms;
    m["cents"] = r.cents;
    m["vibrato"] = r.vibrato;
    m["humaniseText"] = q(r.humanise_text);
    return m;
}

}  // namespace

QVariantMap vocal_glue_seat_map(const SeatView& v) {
    QVariantMap m;
    m["state"] = QString::fromLatin1(seat_state_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["alarm"] = v.alarm;
    m["enabled"] = seat_enabled(v.enabled);
    m["leadName"] = q(v.lead_name);
    m["bedText"] = q(v.bed_text);
    m["regionText"] = q(v.region_text);
    m["regionConfirmed"] = v.region_confirmed;
    m["regionSuggested"] = v.region_suggested;
    m["regionStart"] = v.region_start_s;
    m["regionEnd"] = v.region_end_s;
    m["referenceName"] = q(v.reference_name);
    m["hasReference"] = v.has_reference;
    m["isolationOn"] = v.isolation_on;
    m["showProgress"] = v.show_progress;
    m["evaluation"] = v.evaluation;
    m["budget"] = v.budget;
    m["progressText"] = q(v.progress_text);
    QVariantList features;
    for (const auto& r : v.features) features << feature_map(r);
    m["features"] = features;
    m["withinCount"] = v.within_count;
    m["judgedCount"] = v.judged_count;
    QVariantList groups;
    for (const auto& g : v.groups) groups << group_map(g);
    m["groups"] = groups;
    m["checkedCount"] = v.checked_count;
    m["blockCount"] = v.block_count;
    m["applyLabel"] = q(v.apply_label);
    m["abNote"] = q(v.ab_note);
    m["gainText"] = q(v.gain_text);
    return m;
}

QVariantMap vocal_glue_harmony_map(const HarmonyView& v) {
    QVariantMap m;
    m["state"] = QString::fromLatin1(harmony_state_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["alarm"] = v.alarm;
    m["caution"] = v.caution;
    m["enabled"] = harmony_enabled(v.enabled);
    m["leadName"] = q(v.lead_name);
    m["keyKnown"] = v.key_known;
    m["tonic"] = v.tonic;
    m["minor"] = v.minor;
    m["keyText"] = q(v.key_text);
    m["keyLabel"] = q(v.key_label);
    m["confidence"] = v.confidence;
    m["confidenceText"] = q(v.confidence_text);
    m["uncertain"] = v.uncertain;
    m["confirmed"] = v.confirmed;
    m["keySource"] = q(v.key_source);
    m["preset"] = v.preset;
    QVariantList voices;
    for (const auto& r : v.voices) voices << voice_map(r);
    m["voices"] = voices;
    m["voiceCountText"] = q(v.voice_count_text);
    m["lowCut"] = v.low_cut_hz;
    m["lowCutText"] = q(v.low_cut_text);
    m["formant"] = v.formant_st;
    m["formantText"] = q(v.formant_text);
    m["formantsLabel"] = q(v.formants_label);
    m["vibratoDisabled"] = v.vibrato_disabled;
    m["notesText"] = q(v.notes_text);
    QStringList warnings;
    for (const auto& w : v.warnings) warnings << q(w);
    m["warnings"] = warnings;
    m["showProgress"] = v.show_progress;
    m["progress"] = v.progress;
    m["progressText"] = q(v.progress_text);
    m["renderLabel"] = q(v.render_label);
    m["renderedVoices"] = v.rendered_voices;
    m["previewNote"] = q(v.preview_note);
    m["folderName"] = q(v.folder_name);
    QStringList intervals, keys;
    for (int d = -analyze::kMaxDegreeOffset; d <= analyze::kMaxDegreeOffset; ++d) intervals << q(interval_text(d));
    for (int t = 0; t < 12; ++t) keys << QString::fromLatin1(key_name(t));
    m["intervalChoices"] = intervals;
    m["keyNames"] = keys;
    return m;
}

QVariantMap vocal_glue_values(const std::vector<CellSection>& sections) {
    QVariantMap out;
    for (const auto& s : sections)
        for (const auto& p : s.params) {
            QVariantMap v;
            v["text"] = q(format_value(p, p.value));
            v["position"] = ui_tone_match::param_position(p, p.value);
            v["step"] = p.choices > 1 ? static_cast<int>(p.value - p.min + 0.5) : -1;
            out[q(p.key)] = v;
        }
    return out;
}

}  // namespace sonora::ui
