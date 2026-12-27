// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's guide lines (ADR-0387 section 7): the marked point over
// the rulers and every track, and while a clip is moved, its start with the
// time and the point it is held by. TimelineGuides.qml draws them.
#include <QVariantMap>

#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

QVariantMap SessionModel::guides() const {
    const ViewState& v = ctl_.view();
    const Drag& d = ctl_.drag();
    QVariantMap out;
    const auto line = [&](const QString& name, model::Frames at) {
        const double x = v.x_of(at);
        const bool on = v.width > 0 && x >= 0 && x <= v.width;
        out.insert(name + QStringLiteral("On"), on);
        out.insert(name + QStringLiteral("X"), on ? x : 0.0);
    };
    const auto off = [&](const QString& name) {
        out.insert(name + QStringLiteral("On"), false);
        out.insert(name + QStringLiteral("X"), 0.0);
    };
    const auto time = [&](model::Frames at) {
        return q(format_time(main_fmt_, at, ctl_.snapshot().settings));
    };
    const QString mark = QStringLiteral("mark"), start = QStringLiteral("start"),
                  held = QStringLiteral("held");
    if (ctl_.mark()) line(mark, *ctl_.mark());
    else off(mark);
    // A range drag's start is the range's, not the pressed clip's.
    const model::Frames begins =
        d.start + (d.range ? ctl_.selection().start - d.orig_start : 0);
    const bool moving = d.kind == Drag::Kind::Move && d.moved;
    if (moving) {
        line(start, begins);
        line(held, d.press_frame + (d.start - d.orig_start));
    } else {
        off(start);
        off(held);
    }
    out.insert(QStringLiteral("startText"), moving ? time(begins) : QString());
    out.insert(QStringLiteral("caughtStart"), moving && d.caught == Drag::Caught::Start);
    out.insert(QStringLiteral("caughtHeld"), moving && d.caught == Drag::Caught::Grab);
    return out;
}

void SessionModel::syncGuides() {
    QVariantMap now = guides();
    if (now == seen_guides_) return;
    seen_guides_ = std::move(now);
    emit guidesChanged();
}

void SessionModel::setClipGainLine(bool on) {
    if (on == ctl_.view().gain_lines) return;
    ctl_.set_gain_lines(on);
    sync();
    emit clipGainLineChanged();
}

}  // namespace sonora::ui
