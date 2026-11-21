// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_neural_map.h"

#include <QString>
#include <QStringList>

#include "sonora/ui_tone_match/tone_match_chain.h"
#include "tone_match_view_map.h"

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

QVariantMap badge_map(const BadgeView& b) {
    QVariantMap m;
    m["key"] = q(b.key);
    m["text"] = q(b.text);
    return m;
}

QVariantMap enabled_map(const NeuralEnabled& e) {
    QVariantMap m;
    m["mode"] = e.mode;
    m["dryZone"] = e.dry_zone;
    m["budget"] = e.budget;
    m["bestBudget"] = e.best_budget;
    m["goodEnough"] = e.good_enough;
    m["match"] = e.match;
    m["startOnCpu"] = e.start_on_cpu;
    m["nativeOnly"] = e.native_only;
    m["cancel"] = e.cancel;
    m["stop"] = e.stop;
    m["keepBest"] = e.keep_best;
    m["apply"] = e.apply;
    m["ab"] = e.ab;
    m["savePreset"] = e.save_preset;
    m["nativeInstead"] = e.native_instead;
    m["modelChoice"] = e.model_choice;
    return m;
}

QVariantMap card_map(const ScoreCardView& c) {
    QVariantMap m;
    m["title"] = q(c.title);
    m["score"] = q(c.score);
    m["fill"] = c.fill;
    m["note"] = q(c.note);
    return m;
}

QVariantList modes_list(const std::vector<ModeSegment>& modes) {
    QVariantList out;
    for (const auto& s : modes) {
        QVariantMap m;
        m["key"] = q(s.key);
        m["title"] = q(s.title);
        m["subtitle"] = q(s.subtitle);
        m["selected"] = s.selected;
        m["detected"] = s.detected;
        m["tooltip"] = q(s.tooltip);
        out << m;
    }
    return out;
}

QVariantList phases_list(const std::vector<PhaseView>& phases) {
    QVariantList out;
    for (const auto& p : phases) {
        QVariantMap m;
        m["label"] = q(p.label);
        m["key"] = q(p.key);
        m["state"] = q(p.state);
        out << m;
    }
    return out;
}

QVariantList features_list(const std::vector<FeatureRowView>& rows) {
    QVariantList out;
    for (const auto& r : rows) {
        QVariantMap m;
        m["name"] = q(r.name);
        m["residual"] = q(r.residual);
        m["chip"] = q(r.chip);
        m["tone"] = tone_key(r.tone);
        m["reason"] = q(r.reason);
        out << m;
    }
    return out;
}

QVariantList tone_rows(const std::vector<ToneRow>& rows) {
    QVariantList out;
    for (const auto& r : rows) {
        QVariantMap m;
        m["sha256"] = q(r.sha256);
        m["name"] = q(r.name);
        m["mode"] = q(r.mode_text);
        m["badge"] = badge_map(r.badge);
        m["date"] = q(r.date);
        m["nc"] = r.nc;
        m["damaged"] = r.damaged;
        out << m;
    }
    return out;
}

}  // namespace

QVariantMap neural_view_map(const NeuralView& v) {
    QVariantMap m;
    m["state"] = QString::fromLatin1(nstate_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["mode"] = q(v.modes.empty() ? std::string() : v.modes[static_cast<std::size_t>(v.mode)].key);
    m["modes"] = modes_list(v.modes);
    m["ceilingSentence"] = q(v.ceiling_sentence);
    m["expectedLine"] = q(v.expected_line);
    m["showDry"] = v.show_dry;
    m["dryText"] = q(v.dry_text);
    m["dryHint"] = q(v.dry_hint);
    m["alignmentText"] = q(v.alignment_text);
    m["alignmentCaution"] = v.alignment_caution;
    m["showDi"] = v.show_di;
    m["separationLine"] = q(v.separation_line);
    m["budgetBest"] = v.budget == Budget::Best;
    m["budgetText"] = q(v.budget_text);
    m["bestTooltip"] = q(v.best_tooltip);
    m["goodEnough"] = v.good_enough;
    m["confirmCpu"] = v.confirm_cpu;
    m["showProgress"] = v.show_progress;
    m["phases"] = phases_list(v.phases);
    m["phaseText"] = q(v.phase_text);
    m["progress"] = v.progress;
    m["countText"] = q(v.count_text);
    m["etaText"] = q(v.eta_text);
    m["bestEsrText"] = q(v.best_esr_text);
    m["baselineCard"] = card_map(v.baseline_card);
    m["neuralCard"] = card_map(v.neural_card);
    m["neverWorse"] = q(v.never_worse);
    m["showResult"] = v.show_result;
    m["badge"] = badge_map(v.badge);
    m["keptText"] = q(v.kept_text);
    m["features"] = features_list(v.features);
    m["toneName"] = q(v.tone_name);
    m["ncTag"] = v.nc_tag;
    m["ncTooltip"] = q(v.nc_tooltip);
    m["editedDots"] = v.edited_dots;
    m["toneStatus"] = q(v.tone_status);
    m["abNote"] = q(v.ab_note);
    m["abSource"] = v.ab_source;
    m["pluginWarning"] = q(v.plugin_warning);
    m["pluginInfo"] = q(v.plugin_info);
    m["enabled"] = enabled_map(v.enabled);
    return m;
}

QVariantMap library_map(const LibraryView& v) {
    QVariantMap m;
    QVariantList base;
    for (const auto& b : v.base_models) {
        QVariantMap r;
        r["name"] = q(b.name);
        r["architecture"] = q(b.architecture);
        r["trainedOn"] = q(b.trained_on);
        r["nc"] = b.nc;
        r["damaged"] = b.damaged;
        base << r;
    }
    m["baseModels"] = base;
    m["tones"] = tone_rows(v.tones);
    m["presets"] = tone_rows(v.presets);
    m["baseEmpty"] = q(v.base_empty);
    m["tonesEmpty"] = q(v.tones_empty);
    m["presetsEmpty"] = q(v.presets_empty);
    m["deleteText"] = q(v.delete_text);
    return m;
}

QVariantList tone_cells_sections(const std::vector<CellSection>& sections) { return tone_match_sections(sections); }

QVariantMap tone_cells_values(const std::vector<CellSection>& sections) {
    QVariantMap out;
    for (const auto& s : sections)
        for (const auto& p : s.params) {
            QVariantMap v;
            v["text"] = q(tone_text(p, p.value));
            v["position"] = param_position(p, p.value);
            v["step"] = p.choices > 1 ? static_cast<int>(p.value - p.min + 0.5) : -1;
            out[q(p.key)] = v;
        }
    return out;
}

}  // namespace sonora::ui
