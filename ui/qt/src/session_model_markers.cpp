// SPDX-License-Identifier: GPL-3.0-or-later
//
// The marker ruler's and Memory Locations' editing of one marker: what is
// under the pointer, the drags, the context menu and the typed times. A
// refusal here is held: the hand is on the mouse, not on the status line.
#include <string>

#include "scene_item.h"
#include "session_model.h"
#include "time_format.h"

namespace sonora::ui {

using namespace model;

namespace {

Id to_id(const QString& id) { return static_cast<Id>(id.toULongLong()); }

}  // namespace

QVariantMap SessionModel::markerAt(qreal x, qreal y, qreal height) const {
    const auto hit = ctl_.marker_hit(x, y, height);
    for (const Marker& m : ctl_.markers().markers) {
        if (m.id != hit.marker) continue;
        Frames start = 0, end = 0;
        ctl_.marker_section(m, start, end);
        using Grip = EditController::MarkerGrip;
        const char* grip = hit.grip == Grip::Start ? "start" : hit.grip == Grip::End ? "end" : "move";
        return {{QStringLiteral("id"), QString::number(m.id)},
                {QStringLiteral("x"), ctl_.view().x_of(hit.grip == Grip::End ? end : m.position)},
                {QStringLiteral("grip"), QString::fromLatin1(grip)}};
    }
    return {};
}

void SessionModel::dropMarker(const QString& id, qreal x, const QString& grip) {
    using Grip = EditController::MarkerGrip;
    const Grip g = grip == QLatin1String("start")  ? Grip::Start
                   : grip == QLatin1String("end") ? Grip::End
                                                  : Grip::Move;
    std::string why;
    const bool ok = ctl_.drag_marker_edge(to_id(id), g, x, why);
    if (!ok) emit heldNotice(QString::fromStdString(why));
    run(ok, why);
}

void SessionModel::selectMarker(const QString& id) {
    std::string why;
    run(ctl_.recall_marker(to_id(id), why), why);
}

void SessionModel::deleteMarker(const QString& id) {
    std::string why;
    run(ctl_.remove_marker(to_id(id), why), why);
}

void SessionModel::setMarkerFromSelection(const QString& id, bool start, bool end) {
    std::string why;
    const bool ok = ctl_.marker_to_selection(to_id(id), start, end, why);
    if (!ok) emit heldNotice(QString::fromStdString(why));
    run(ok, why);
}

QString SessionModel::setMarkerTime(int row, bool end, const QString& text) {
    const auto& list = ctl_.markers().markers;
    if (row < 0 || row >= static_cast<int>(list.size())) {
        return QStringLiteral("that marker is no longer in the session");
    }
    const Marker m = list[static_cast<std::size_t>(row)];
    const std::string typed = text.trimmed().toStdString();
    std::string why;
    Frames at = 0;
    Frames start = m.position, stop = m.position + m.length;
    if (end && typed.empty()) {
        stop = start;
    } else if (!parse_time(main_fmt_, typed, ctl_.snapshot().settings, at, why)) {
        return QString::fromStdString(why);
    } else if (end) {
        stop = at;
        if (stop <= start) return QStringLiteral("a marker's end must come after its start");
    } else {
        start = at;
        if (m.length == 0) stop = at;
    }
    if (!run(ctl_.set_marker_range(m.id, start, stop, why), why)) return QString::fromStdString(why);
    return QString();
}

int SessionModel::selectedMarkerRow() const {
    const Id picked = ctl_.selected_marker();
    const auto& list = ctl_.markers().markers;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].id == picked) return static_cast<int>(i);
    }
    return -1;
}

void SessionModel::releaseMarker() {
    if (ctl_.selected_marker() == kNoId) return;
    ctl_.release_marker();
    // A press on the very same range changes no selection, so say so.
    for (SceneItem* item : items_) item->markDirty(kDirtySelection);
    emit selectionChanged();
}

}  // namespace sonora::ui
