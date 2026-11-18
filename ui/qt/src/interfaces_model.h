// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Interfaces (ADR-0289, protocol 102): the audio interfaces the
// engine runs at once, which is the clock master, and what to do about one
// that is missing or gone. Context property `interfaces`.
//
// Everything shown is the engine's: the DeviceSet event for the list, the
// missing and lost interfaces; the state block's InterfaceState (fed with
// set_live()) for lock, drift and latency. A follower with no live read is
// shown as "Follower" with no drift, never a guessed lock.
//
// Held, never the 2.5 s status line: a command's refusal (the engine holds it
// until the next command), a lost interface's banner (until dismissed or a
// session opens), and the missing-interface dialog (until Skip or Stop).
// Per-session state (what was skipped, which losses were dismissed) goes
// when a session opens.
//
// The interface names are numbers (interface_text.h); a unit key is what the
// commands carry and is never shown.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/device_set.h"

namespace sonora::ui {

class InterfacesModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool reported READ reported NOTIFY changed)
    // More than one interface: the pickers group by interface.
    Q_PROPERTY(bool multiple READ multiple NOTIFY changed)
    // [{unitKey, number, name, channels, state, stateText, master, canMaster,
    // latency, latencyKind, drift, xruns}]
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QString masterName READ masterName NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)
    // Why Record would be refused now, from the live locks; empty when not.
    Q_PROPERTY(QString armHint READ armHint NOTIFY changed)
    Q_PROPERTY(QStringList lostBanners READ lostBanners NOTIFY changed)
    // [{label, reason, tracks: [name]}]: the tracks with no interface.
    Q_PROPERTY(QVariantList unassigned READ unassigned NOTIFY changed)
    Q_PROPERTY(bool missingOpen READ missingOpen NOTIFY changed)
    Q_PROPERTY(QString missingText READ missingText NOTIFY changed)

public:
    using Send = std::function<uint64_t(const std::string& command, const std::string& argument)>;
    using Capability = std::function<bool()>;
    using Rate = std::function<uint32_t()>;
    using TrackName = std::function<QString(uint64_t id)>;

    explicit InterfacesModel(QObject* parent = nullptr) : QObject(parent) {}
    void set_link(Send send, Capability available, Rate rate, TrackName name);

    // The engine's DeviceSet event, decoded.
    void on_report(const api::DeviceSetReport& report);
    // The state block's interfaces, by display_index, read at the UI tick.
    void set_live(std::vector<api::InterfaceFields> live);
    // A session opened: what was skipped or dismissed belonged to the last one.
    void on_session_opened();
    // A new connection: the engine sends its standing report again.
    void reset();

    Q_INVOKABLE bool refresh();
    // False, with refusal() saying why, when nothing was sent. The engine
    // refuses it while a take records and says so in its next report.
    Q_INVOKABLE bool setMaster(const QString& unit_key);
    Q_INVOKABLE bool measure(const QString& unit_key);
    // Skip: the tracks stay in the session with input none and bind again
    // when the interface returns. Stop: the open is cancelled.
    Q_INVOKABLE void skip();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void dismissLost(int index);
    Q_INVOKABLE void dismissRefusal();
    // The input picker's headings: [{name, first, count}] over `total` flat
    // inputs; one unnamed group when the interfaces are one or unknown.
    Q_INVOKABLE QVariantList inputGroups(int total) const;
    // "Interface N" for flat output `first` (from 0), "" when one or unknown.
    Q_INVOKABLE QString outputInterface(int first) const;

    bool open() const { return open_; }
    void setOpen(bool on);
    Q_INVOKABLE void toggleOpen() { setOpen(!open_); }
    bool available() const { return available_ && available_(); }
    bool reported() const { return reported_; }
    bool multiple() const { return report_.interfaces.size() > 1; }
    QVariantList rows() const;
    QString masterName() const;
    QString refusal() const { return refusal_; }
    QString armHint() const;
    QStringList lostBanners() const;
    QVariantList unassigned() const;
    bool missingOpen() const { return !pending_.empty(); }
    QString missingText() const;
    const api::DeviceSetReport& report() const { return report_; }

signals:
    void changed();
    // Stop on the dialog: the session being opened is not to be kept.
    void openCancelled(const QString& why);

private:
    bool send(const char* command, const std::string& unit_key, const char* what);
    void recompute_pending();
    const api::InterfaceFields* live_of(uint32_t index) const;
    std::vector<std::size_t> shown_losses() const;

    api::DeviceSetReport report_;
    std::vector<api::InterfaceFields> live_;
    bool reported_ = false;
    bool open_ = false;
    QString refusal_;
    std::set<std::string> skipped_;   // unit keys the operator chose to skip
    std::set<std::pair<uint32_t, uint64_t>> dismissed_;   // (interface, frame)
    std::vector<std::size_t> pending_;   // indexes into report_.unassigned awaiting Skip/Stop
    Send send_;
    Capability available_;
    Rate rate_;
    TrackName track_name_;
};

}  // namespace sonora::ui
