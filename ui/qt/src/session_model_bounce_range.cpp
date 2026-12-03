// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's RANGE block (ADR-0302): the Edit selection, the loop
// range, the markers and the session's end, read from the replicated model
// and handed to plan_bounce_range(). The window asks again whenever one of them or one of
// its own fields changes, so what it shows is what the OK button sends.
#include <QVariantList>
#include <QVariantMap>

#include "bounce_range.h"
#include "bounce_range_markers.h"
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

namespace {

QVariantMap to_map(const BounceRangePlan& p) {
    QVariantMap m;
    m.insert(QStringLiteral("ok"), p.ok);
    m.insert(QStringLiteral("why"), q(p.why));
    m.insert(QStringLiteral("start"), static_cast<qlonglong>(p.start));
    m.insert(QStringLiteral("end"), static_cast<qlonglong>(p.end));
    m.insert(QStringLiteral("preroll"), static_cast<qlonglong>(p.preroll));
    m.insert(QStringLiteral("startText"), q(p.start_text));
    m.insert(QStringLiteral("endText"), q(p.end_text));
    m.insert(QStringLiteral("lengthText"), q(p.length_text));
    m.insert(QStringLiteral("stamp"), q(p.stamp));
    m.insert(QStringLiteral("label"), q(p.label));
    m.insert(QStringLiteral("tailOn"), p.tail_on);
    m.insert(QStringLiteral("selectionAvailable"), p.selection_available);
    m.insert(QStringLiteral("loopAvailable"), p.loop_available);
    m.insert(QStringLiteral("markersAvailable"), p.markers_available);
    return m;
}

}  // namespace

QVariantMap SessionModel::bounceRange(const QString& kind, const QString& custom_start,
                                      const QString& custom_end, int tail, const QString& tail_text,
                                      const QString& preroll_text, qlonglong marker) const {
    const auto& sel = ctl_.selection();
    const model::SessionSettings& s = ctl_.snapshot().settings;
    BounceRangeInput in;
    in.kind = parse_bounce_range_kind(kind.toStdString());
    in.selection_start = sel.start;
    in.selection_end = sel.end;
    in.loop_start = s.transport.loop[0];
    in.loop_end = s.transport.loop[1];
    in.session_end = ctl_.session_end();
    in.custom_start = custom_start.toStdString();
    in.custom_end = custom_end.toStdString();
    in.markers = ctl_.markers().markers;
    in.marker = static_cast<model::Id>(marker);
    in.tail = tail;
    in.tail_text = tail_text.toStdString();
    in.preroll_text = preroll_text.toStdString();
    in.format = main_fmt_;
    return to_map(plan_bounce_range(in, s));
}

QString SessionModel::bounceRangeDefault() const {
    if (default_bounce_marker(ctl_.markers().markers) != 0) return QStringLiteral("marker");
    return ctl_.selection().has_range() ? QStringLiteral("selection") : QStringLiteral("whole");
}

qlonglong SessionModel::bounceRangeDefaultMarker() const {
    const auto& markers = ctl_.markers().markers;
    const model::Id id = default_bounce_marker(markers);
    if (id != 0) return static_cast<qlonglong>(id);
    return markers.empty() ? 0 : static_cast<qlonglong>(markers.front().id);
}

QVariantList SessionModel::bounceRangeMarkers() const {
    const auto& markers = ctl_.markers().markers;
    const model::Frames session_end = ctl_.session_end();
    const model::SessionSettings& s = ctl_.snapshot().settings;
    QVariantList out;
    for (const model::Marker& m : markers) {
        model::Frames a = 0, b = 0;
        std::string why;
        // A marker the block would refuse still lists, so the operator sees
        // why when it is picked, rather than wondering where it went.
        const bool ok = bounce_marker_bounds(markers, m.id, session_end, a, b, why);
        QVariantMap row;
        row.insert(QStringLiteral("id"), static_cast<qlonglong>(m.id));
        row.insert(QStringLiteral("name"), q(m.name));
        row.insert(QStringLiteral("range"), m.length > 0);
        row.insert(QStringLiteral("text"),
                   ok ? q(format_time(main_fmt_, a, s) + " - " + format_time(main_fmt_, b, s))
                      : QStringLiteral("past the end"));
        out.append(row);
    }
    return out;
}

QString SessionModel::bounceRangeHint() const {
    return QString::fromLatin1(time_entry_hint(main_fmt_));
}

}  // namespace sonora::ui
