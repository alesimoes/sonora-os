// SPDX-License-Identifier: GPL-3.0-or-later
//
// The monitor's source selector (ADR-0354 section 1): Master, then every bus,
// then every track; the engine's one tap listens to the one chosen. Choosing
// is a command (SetLoudnessMonitorSource); this model says what the operator
// wants (`wanted`) and what has been sent (`active`):
//   - while the window is closed the tap is Off and costs nothing; opening
//     sends the wanted source, closing sends Off;
//   - a choice that cannot be sent (engine gone, command refused) is refused
//     in `refusal`, held until the next success, and the selection does not
//     move: a selector showing a strip the engine does not listen to lies;
//   - a strip that disappears while selected drops the monitor back to the
//     Master, with a held notice saying so.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <cstdint>
#include <functional>
#include <vector>

#include "loudness/monitor_types.h"

namespace sonora::ui {

struct StripEntry {
    MonitorKind kind = MonitorKind::Track;
    uint64_t id = 0;
    QString name;
    bool operator==(const StripEntry& o) const { return kind == o.kind && id == o.id && name == o.name; }
};

class MonitorSourceModel : public QObject {
    Q_OBJECT
    // Each entry: {label, kind (1 master, 2 bus, 3 track), id, current}.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(QString currentLabel READ currentLabel NOTIFY currentChanged)
    // Whether the engine has been told to listen (the window is open).
    Q_PROPERTY(bool active READ active NOTIFY currentChanged)
    Q_PROPERTY(QString refusal READ refusal NOTIFY refusalChanged)

public:
    // Sends SetLoudnessMonitorSource; the command's sequence number, 0 when it
    // was not sent.
    using Sender = std::function<uint64_t(MonitorKind kind, uint64_t strip_id)>;

    explicit MonitorSourceModel(Sender send, QObject* parent = nullptr);

    QVariantList entries() const;
    int currentIndex() const;
    QString currentLabel() const;
    bool active() const { return active_; }
    QString refusal() const { return refusal_; }
    MonitorKind wantedKind() const { return wanted_kind_; }
    uint64_t wantedId() const { return wanted_id_; }
    const std::vector<StripEntry>& strips() const { return strips_; }

    // The strips, buses and tracks, as the session has them now; the Master
    // is always first and is not in `strips`. Cheap when nothing changed.
    void syncStrips(const std::vector<StripEntry>& strips);
    // The engine's heartbeat: a choice is refused while it is gone.
    void setAlive(bool alive) { alive_ = alive; }

    // Picks an entry of `entries`; true when the choice stands.
    Q_INVOKABLE bool select(int index);
    // Picks a strip by kind and id (the strip's context menu); refused with a
    // reason when the session has no such strip.
    Q_INVOKABLE bool selectStrip(int kind, qulonglong id);
    // The window opened or closed: tell the engine to listen to the wanted
    // source, or to stop. activate() is a no-op while already active.
    bool activate();
    void deactivate();
    // The engine went away (or was replaced): its tap starts Off again, so the
    // next activate() sends the wanted source anew.
    void engineLost();
    // A session opened: the previous session's strips and choice are gone.
    void sessionOpened();
    Q_INVOKABLE void clearRefusal() { hold(QString()); }

signals:
    void entriesChanged();
    void currentChanged();
    void refusalChanged();

private:
    bool choose(MonitorKind kind, uint64_t id);
    bool has(MonitorKind kind, uint64_t id) const;
    QString labelOf(MonitorKind kind, uint64_t id) const;
    bool send(MonitorKind kind, uint64_t id, const QString& what);
    void hold(const QString& why);

    Sender send_;
    std::vector<StripEntry> strips_;
    MonitorKind wanted_kind_ = MonitorKind::Master;
    uint64_t wanted_id_ = 0;
    bool active_ = false;
    bool alive_ = false;
    QString refusal_;
};

}  // namespace sonora::ui
