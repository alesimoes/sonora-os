// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_panel_view.h"

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <cmath>

namespace sonora::ui {
namespace {

using ui_pitch::PitchEditorModel;

QVariantList note_list(const std::vector<ui_pitch::NoteBlob>& blobs) {
    QVariantList out;
    for (const ui_pitch::NoteBlob& b : blobs) {
        QVariantMap m;
        m.insert(QStringLiteral("index"), b.index);
        m.insert(QStringLiteral("x"), b.x);
        m.insert(QStringLiteral("y"), b.y);
        m.insert(QStringLiteral("w"), b.w);
        m.insert(QStringLiteral("h"), b.h);
        m.insert(QStringLiteral("originY"), b.origin_y);
        m.insert(QStringLiteral("originX"), b.origin_x);
        m.insert(QStringLiteral("originW"), b.origin_w);
        m.insert(QStringLiteral("moved"), b.moved);
        m.insert(QStringLiteral("edited"), b.edited);
        m.insert(QStringLiteral("selected"), b.selected);
        m.insert(QStringLiteral("label"), QString::fromStdString(b.label));
        out.push_back(m);
    }
    return out;
}

QVariantList proposal_list(const std::vector<ui_pitch::ProposalMark>& marks) {
    QVariantList out;
    for (const ui_pitch::ProposalMark& p : marks) {
        QVariantMap m;
        m.insert(QStringLiteral("note"), p.note);
        m.insert(QStringLiteral("x"), p.x);
        m.insert(QStringLiteral("y"), p.y);
        m.insert(QStringLiteral("w"), p.w);
        m.insert(QStringLiteral("h"), p.h);
        m.insert(QStringLiteral("accepted"), p.accepted);
        m.insert(QStringLiteral("label"), QString::fromStdString(p.label));
        out.push_back(m);
    }
    return out;
}

QVariantList curve_list(const ui_pitch::Curves& curves) {
    QVariantList out;
    for (const std::vector<double>& line : curves) {
        QVariantList points;
        for (const double v : line) points.push_back(v);
        out.push_back(QVariant(points));
    }
    return out;
}

QVariantList row_list(const std::vector<ui_pitch::RulerRow>& rows) {
    QVariantList out;
    for (const ui_pitch::RulerRow& r : rows) {
        QVariantMap m;
        m.insert(QStringLiteral("y"), r.y);
        m.insert(QStringLiteral("h"), r.h);
        m.insert(QStringLiteral("name"), QString::fromStdString(r.name));
        m.insert(QStringLiteral("black"), r.black);
        out.push_back(m);
    }
    return out;
}

QVariantMap inspector(const PitchEditorModel& m) {
    QVariantMap out;
    if (m.shown_note() < 0) {
        out.insert(QStringLiteral("none"), true);
        return out;
    }
    const ui_pitch::EditNote& n = m.note(std::size_t(m.shown_note()));
    const api::TuneNote& t = n.tune;
    const auto named = [](double cents) {
        return QString::fromStdString(ui_pitch::note_name(cents) + " " + ui_pitch::cents_off_label(cents));
    };
    const std::vector<int> scope = m.targets();
    const int count = int(scope.size());
    const bool all = m.selected() < 0;
    out.insert(QStringLiteral("all"), all);
    out.insert(QStringLiteral("count"), count);
    out.insert(QStringLiteral("name"), all ? QStringLiteral("All notes")
                                         : count > 1 ? QStringLiteral("%1 notes").arg(count)
                                                 : named(ui_pitch::sounding_cents(n)));
    out.insert(QStringLiteral("found"), named(n.sung_cents));
    const double shift = ui_pitch::sounding_cents(n) - n.sung_cents;
    out.insert(QStringLiteral("shift"), shift);
    bool shift_mixed = false;
    bool any_moved = false, timing_mixed = false;
    int timing = 0;
    for (const int i : scope) {
        const ui_pitch::EditNote& other = m.note(std::size_t(i));
        if (m.was_moved(std::size_t(i))) {
            timing_mixed = timing_mixed || (any_moved && other.timing_pct != timing);
            timing = other.timing_pct;
            any_moved = true;
        }
        shift_mixed = shift_mixed ||
                      std::fabs(ui_pitch::sounding_cents(other) - other.sung_cents - shift) >= 0.5;
    }
    out.insert(QStringLiteral("shiftMixed"), shift_mixed);
    QVariantMap mixed;
    for (const char* dial : {"centre", "drift", "vibrato", "transition", "formant", "gain", "rate",
                             "depth", "delay", "attack"}) {
        ui_pitch::NoteField field;
        if (ui_pitch::note_field(dial, field)) mixed.insert(QLatin1String(dial), m.mixed(field));
    }
    mixed.insert(QStringLiteral("timing"), timing_mixed);
    out.insert(QStringLiteral("mixed"), mixed);
    out.insert(QStringLiteral("moved"), any_moved);
    out.insert(QStringLiteral("timing"), timing);
    out.insert(QStringLiteral("sungRate"), n.sung_rate_hz);
    out.insert(QStringLiteral("sungDepth"), n.sung_depth_cents);
    out.insert(QStringLiteral("centre"), t.correction_pct);
    out.insert(QStringLiteral("drift"), t.drift_pct);
    out.insert(QStringLiteral("vibrato"), t.vibrato_pct);
    out.insert(QStringLiteral("transition"), t.transition_ms);
    out.insert(QStringLiteral("formant"), t.formant_cents);
    out.insert(QStringLiteral("gain"), t.gain_db);
    const int with_vibrato = int(m.with_added_vibrato());
    out.insert(QStringLiteral("vibratoCount"), with_vibrato);
    out.insert(QStringLiteral("added"), with_vibrato == count);
    out.insert(QStringLiteral("rate"), t.vibrato_rate_hz);
    out.insert(QStringLiteral("depth"), t.vibrato_depth_cents);
    out.insert(QStringLiteral("delay"), t.vibrato_delay_ms);
    out.insert(QStringLiteral("attack"), t.vibrato_attack_ms);
    return out;
}

// What the operator should know before Apply, if anything.
QString warning(const PitchEditorModel& m) {
    if (!m.preview_problem().empty()) return QString::fromStdString(m.preview_problem());
    for (std::size_t i = 0; i < m.size(); ++i) {
        if (std::fabs(ui_pitch::sounding_cents(m.note(i)) - m.note(i).sung_cents) >
            ui_pitch::kWarnShiftCents) {
            return QStringLiteral("A shift of more than 500 cents can sound unnatural.");
        }
        const api::TuneNote& t = m.note(i).tune;
        const double stretch = double(api::tune_heard_end(t) - api::tune_heard_start(t)) /
                               double(t.end - t.start);
        if (stretch > ui_pitch::kWarnStretch || stretch < 1.0 / ui_pitch::kWarnStretch) {
            return QStringLiteral("A note more than half as long again, or a third shorter, can sound unnatural.");
        }
    }
    return QString();
}

}  // namespace

void show_pitch_model(QQuickItem* panel, const PitchEditorModel& m,
                      const ui_pitch::PitchViewport& v) {
    QStringList keys, scales;
    for (int k = 0; k < 12; ++k) keys << QString::fromStdString(ui_pitch::key_name(k));
    for (int s = 0; s <= int(pitch::Scale::MinorPentatonic); ++s) {
        scales << QString::fromStdString(ui_pitch::scale_name(pitch::Scale(s)));
    }
    const bool can_edit = m.is_open() && !m.pending();
    panel->setProperty("available", m.capability().available);
    panel->setProperty("reason", QString::fromStdString(m.capability().reason));
    panel->setProperty("regionName", QString::fromStdString(m.region().name));
    panel->setProperty("status", QString::fromStdString(m.status()));
    panel->setProperty("notice", QString::fromStdString(m.notice()));
    panel->setProperty("warning", warning(m));
    panel->setProperty("rows", row_list(ui_pitch::ruler_rows(v)));
    panel->setProperty("notes", note_list(ui_pitch::note_blobs(m, v)));
    panel->setProperty("sungCurves", curve_list(ui_pitch::sung_curves(m, v)));
    panel->setProperty("resultCurves", curve_list(ui_pitch::result_curves(m, v)));
    panel->setProperty("inspector", inspector(m));
    panel->setProperty("keyNames", keys);
    panel->setProperty("scaleNames", scales);
    panel->setProperty("snapMode", int(m.snap_mode()));
    panel->setProperty("key", m.key());
    panel->setProperty("scale", int(m.scale()));
    panel->setProperty("keyNote", QString::fromStdString(m.key_note()));
    panel->setProperty("amount", m.amount());
    panel->setProperty("canEdit", can_edit);
    panel->setProperty("canUndoEdit", m.can_undo_edit());
    panel->setProperty("canRedoEdit", m.can_redo_edit());
    panel->setProperty("canApply", m.can_apply() && m.capability().available);
    panel->setProperty("canTime", m.capability().timing);
    panel->setProperty("proposals", proposal_list(ui_pitch::proposal_marks(m, v)));
    panel->setProperty("proposalCount", int(m.proposals().size()));
    panel->setProperty("acceptedCount", int(m.accepted_proposals()));
    panel->setProperty("timingAmount", m.timing_amount());
}

}  // namespace sonora::ui
