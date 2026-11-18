// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_panel_view.h"

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "sonora/ui_pitch/pitch_view.h"

namespace sonora::ui {
namespace {

using ui_pitch::PitchEditorModel;

QVariantList note_list(const std::vector<ui_pitch::NoteBlob>& blobs) {
    QVariantList out;
    for (const ui_pitch::NoteBlob& b : blobs) {
        QVariantList contour;
        for (const double v : b.contour) contour.push_back(v);
        QVariantMap m;
        m.insert(QStringLiteral("x"), b.x);
        m.insert(QStringLiteral("y"), b.y);
        m.insert(QStringLiteral("w"), b.w);
        m.insert(QStringLiteral("h"), b.h);
        m.insert(QStringLiteral("originY"), b.origin_y);
        m.insert(QStringLiteral("moved"), b.moved);
        m.insert(QStringLiteral("selected"), b.selected);
        m.insert(QStringLiteral("label"), QString::fromStdString(b.label));
        m.insert(QStringLiteral("contour"), contour);
        out.push_back(m);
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
    if (m.selected() < 0) {
        out.insert(QStringLiteral("none"), true);
        return out;
    }
    const std::size_t i = std::size_t(m.selected());
    const auto named = [](double cents) {
        return QString::fromStdString(ui_pitch::note_name(cents) + " " + ui_pitch::cents_off_label(cents));
    };
    out.insert(QStringLiteral("name"), named(m.pitch_cents(i)));
    out.insert(QStringLiteral("found"), named(m.note(i).median_cents));
    out.insert(QStringLiteral("shift"), m.edit(i).shift_cents);
    out.insert(QStringLiteral("straighten"), 100.0 * (1.0 - m.edit(i).drift_scale));
    out.insert(QStringLiteral("vibrato"), 100.0 * m.edit(i).vibrato_scale);
    out.insert(QStringLiteral("formant"), m.edit(i).formant_cents);
    out.insert(QStringLiteral("gain"), m.edit(i).gain_db);
    return out;
}

}  // namespace

void show_pitch_model(QQuickItem* panel, const PitchEditorModel& m) {
    const double w = panel->property("canvasWidth").toDouble();
    const double h = panel->property("canvasHeight").toDouble();
    const ui_pitch::PitchViewport v = ui_pitch::fit_viewport(m, w, h);
    QStringList keys, scales;
    for (int k = 0; k < 12; ++k) keys << QString::fromStdString(ui_pitch::key_name(k));
    for (int s = 0; s <= int(pitch::Scale::MinorPentatonic); ++s) {
        scales << QString::fromStdString(ui_pitch::scale_name(pitch::Scale(s)));
    }
    const bool can_edit = m.is_open() && !m.pending() && !m.stale();
    panel->setProperty("available", m.capability().available);
    panel->setProperty("reason", QString::fromStdString(m.capability().reason));
    panel->setProperty("regionName", QString::fromStdString(m.region().name));
    panel->setProperty("status", QString::fromStdString(m.status()));
    panel->setProperty("notice", QString::fromStdString(m.notice()));
    panel->setProperty("rows", row_list(ui_pitch::ruler_rows(v)));
    panel->setProperty("notes", note_list(ui_pitch::note_blobs(m, v)));
    panel->setProperty("inspector", inspector(m));
    panel->setProperty("keyNames", keys);
    panel->setProperty("scaleNames", scales);
    panel->setProperty("snapMode", int(m.snap_mode()));
    panel->setProperty("key", m.key());
    panel->setProperty("scale", int(m.scale()));
    panel->setProperty("amount", m.amount());
    panel->setProperty("canEdit", can_edit);
    panel->setProperty("canApply", can_edit && m.capability().available && m.edited());
}

}  // namespace sonora::ui
