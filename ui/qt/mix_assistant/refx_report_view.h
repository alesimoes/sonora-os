// SPDX-License-Identifier: GPL-3.0-or-later
//
// A `sonora.refx/1` report as the panel shows it: per stem, per effect a
// row with the value, its unit, the grade in ADR-0324's words and the reason
// the analyzer gave. Parsed here from the JSON text with Qt's own reader so
// the interface depends on no analysis code. The view only formats; it adds
// no judgement and no grade of its own.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace sonora::ui {

struct RefxRowView {
    QString kind;      // "Reverb", "Delay"...
    QString value;     // "decay 1.80 s, pre-delay 28 ms"; empty when not reached
    QString grade;     // "Exact" | "Matched" | "Approximate" | "Not reached"
    QString grade_key; // "exact" | "matched" | "approximate" | "not_reached"
    QString reason;
};

struct RefxStemView {
    QString role;  // "Vocal", "Guitar"...
    QList<RefxRowView> rows;
};

struct RefxReportView {
    QString separation_model;     // empty on the classical path
    bool non_commercial = false;  // the separator's licence: say so on the panel
    QString reference_line;       // "3:21, 44100 Hz, 96 BPM": numbers, never a name
    QString reference_sha256;     // the report's name in the cache
    bool lossy_source = false;    // `source.kind` is online_lossy (ADR-0350)
    QList<RefxStemView> stems;
    QStringList unreached;
};

// False, with `error` (one readable line), for text that is not a report of
// this format, a grade or kind it does not know, or an Exact grade on a stem:
// a blind estimate from a mix never earns it, and a panel that showed it
// would lie.
bool parse_refx_view(const QByteArray& json, RefxReportView& out, QString& error);

// The QML shape: [{role, rows: [{kind, value, grade, gradeKey, reason}]}].
QVariantList refx_stems_variant(const RefxReportView& view);

// Label of one parameter id with its unit: ("decay_s_1k", 1.8) -> "decay 1k: 1.80 s".
QString refx_param_text(const QString& id, double value);

}  // namespace sonora::ui
