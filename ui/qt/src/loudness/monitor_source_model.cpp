// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/monitor_source_model.h"

#include <QVariantMap>

namespace sonora::ui {

MonitorSourceModel::MonitorSourceModel(Sender send, QObject* parent)
    : QObject(parent), send_(std::move(send)) {}

bool MonitorSourceModel::has(MonitorKind kind, uint64_t id) const {
    if (kind == MonitorKind::Master) return true;
    for (const StripEntry& s : strips_) {
        if (s.kind == kind && s.id == id) return true;
    }
    return false;
}

QString MonitorSourceModel::labelOf(MonitorKind kind, uint64_t id) const {
    if (kind == MonitorKind::Master) return QStringLiteral("Master");
    for (const StripEntry& s : strips_) {
        if (s.kind == kind && s.id == id) return s.name;
    }
    return QString();
}

QVariantList MonitorSourceModel::entries() const {
    QVariantList out;
    const int current = currentIndex();
    auto add = [&](MonitorKind kind, uint64_t id, const QString& label) {
        QVariantMap m;
        m[QStringLiteral("label")] = label;
        m[QStringLiteral("kind")] = static_cast<int>(kind);
        m[QStringLiteral("id")] = static_cast<qulonglong>(id);
        m[QStringLiteral("current")] = out.size() == current;
        out << m;
    };
    add(MonitorKind::Master, 0, labelOf(MonitorKind::Master, 0));
    for (const StripEntry& s : strips_) add(s.kind, s.id, s.name);
    return out;
}

int MonitorSourceModel::currentIndex() const {
    if (wanted_kind_ == MonitorKind::Master) return 0;
    for (std::size_t i = 0; i < strips_.size(); ++i) {
        if (strips_[i].kind == wanted_kind_ && strips_[i].id == wanted_id_) return static_cast<int>(i) + 1;
    }
    return 0;
}

QString MonitorSourceModel::currentLabel() const { return labelOf(wanted_kind_, wanted_id_); }

void MonitorSourceModel::hold(const QString& why) {
    if (refusal_ == why) return;
    refusal_ = why;
    emit refusalChanged();
}

bool MonitorSourceModel::send(MonitorKind kind, uint64_t id, const QString& what) {
    if (!alive_) {
        hold(QStringLiteral("The engine is not responding: %1 was not changed.").arg(what));
        return false;
    }
    if (!send_ || send_(kind, id) == 0) {
        hold(QStringLiteral("The monitor source was not sent: %1 was not changed.").arg(what));
        return false;
    }
    return true;
}

bool MonitorSourceModel::choose(MonitorKind kind, uint64_t id) {
    if (active_ && !send(kind, id, QStringLiteral("the monitored strip"))) return false;
    const bool moved = kind != wanted_kind_ || id != wanted_id_;
    wanted_kind_ = kind;
    wanted_id_ = id;
    hold(QString());
    if (moved) emit currentChanged();
    return true;
}

bool MonitorSourceModel::select(int index) {
    if (index < 0 || index > static_cast<int>(strips_.size())) return false;
    if (index == 0) return choose(MonitorKind::Master, 0);
    const StripEntry& s = strips_[static_cast<std::size_t>(index) - 1];
    return choose(s.kind, s.id);
}

bool MonitorSourceModel::selectStrip(int kind, qulonglong id) {
    const auto k = static_cast<MonitorKind>(kind);
    if (k == MonitorKind::Off || !has(k, id)) {
        hold(QStringLiteral("That strip is not in the session: the monitor was not changed."));
        return false;
    }
    return choose(k, id);
}

bool MonitorSourceModel::activate() {
    if (active_) return true;
    if (!send(wanted_kind_, wanted_id_, QStringLiteral("the monitor"))) return false;
    active_ = true;
    hold(QString());
    emit currentChanged();
    return true;
}

void MonitorSourceModel::deactivate() {
    if (!active_) return;
    active_ = false;
    // Best effort: with the engine gone there is nothing left to switch off.
    if (alive_ && send_) send_(MonitorKind::Off, 0);
    emit currentChanged();
}

void MonitorSourceModel::syncStrips(const std::vector<StripEntry>& strips) {
    if (strips == strips_) return;
    strips_ = strips;
    emit entriesChanged();
    if (has(wanted_kind_, wanted_id_)) {
        emit currentChanged();   // the index may have moved
        return;
    }
    wanted_kind_ = MonitorKind::Master;
    wanted_id_ = 0;
    // The engine already switched its tap off with the strip; say where the
    // monitor went instead.
    if (active_) send(MonitorKind::Master, 0, QStringLiteral("the monitor"));
    hold(QStringLiteral("The monitored strip was removed: the monitor follows the Master."));
    emit currentChanged();
}

void MonitorSourceModel::engineLost() {
    if (!active_) return;
    active_ = false;
    emit currentChanged();
}

void MonitorSourceModel::sessionOpened() {
    strips_.clear();
    wanted_kind_ = MonitorKind::Master;
    wanted_id_ = 0;
    active_ = false;   // a new session's tap starts Off
    hold(QString());
    emit entriesChanged();
    emit currentChanged();
}

}  // namespace sonora::ui
