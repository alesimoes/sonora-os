// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Preferences > Audio device (ADR-0248, protocol 78): the devices the
// engine sees, the one it records from, and the operator's pick. The list is
// the engine's AudioDevices event, never the interface's own guess; Refresh
// asks the engine to look again (a card plugged in since), and Apply asks it
// to move the stream. What is shown changes only when the engine says so, so
// a refused Apply leaves the device in use shown and holds the engine's
// reason until the next choice (a refusal the operator must see is not a
// status line that fades).
//
// Context property `audioDevices`. Only the engine's own commands are sent;
// with an engine that does not announce "audio.device", the row says so and
// offers nothing.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <string>

#include "sonora/api/audio_device.h"

namespace sonora::ui {

class AudioDeviceControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool reported READ reported NOTIFY changed)
    Q_PROPERTY(bool noDevice READ noDevice NOTIFY changed)
    Q_PROPERTY(bool needsChoice READ needsChoice NOTIFY changed)
    Q_PROPERTY(QString current READ current NOTIFY changed)
    Q_PROPERTY(QString stateText READ stateText NOTIFY changed)
    Q_PROPERTY(QStringList devices READ devices NOTIFY changed)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY changed)
    Q_PROPERTY(int selectedIndex READ selectedIndex NOTIFY changed)
    Q_PROPERTY(bool canApply READ canApply NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)

public:
    // Sends an engine command with its argument; its seq, or 0 when it
    // could not be sent.
    using Send = std::function<uint64_t(const std::string& command, const std::string& argument)>;
    // Whether the engine announced "audio.device"; asked at each use, as a
    // reconnected engine may be another build.
    using Capability = std::function<bool()>;

    explicit AudioDeviceControls(QObject* parent = nullptr) : QObject(parent) {}
    void set_link(Send send, Capability available) {
        send_ = std::move(send);
        available_ = std::move(available);
        emit changed();
    }

    // The engine's AudioDevices event, decoded.
    void on_report(const api::AudioDeviceReport& report);
    // A new connection: the engine sends its standing report again.
    void reset();

    Q_INVOKABLE void choose(int index);
    // False, with refusal() saying why, when nothing was sent.
    Q_INVOKABLE bool refresh();
    Q_INVOKABLE bool apply();

    bool available() const { return available_ && available_(); }
    bool reported() const { return reported_; }
    bool noDevice() const { return reported_ && report_.state == api::AudioDeviceState::None; }
    // No device in use and some to pick from: the window asks for a choice.
    bool needsChoice() const { return noDevice() && !report_.devices.empty(); }
    QString current() const { return QString::fromStdString(report_.current); }
    QString stateText() const;
    QStringList devices() const;
    int currentIndex() const;
    int selectedIndex() const { return selected_; }
    bool canApply() const;
    const QString& refusal() const { return refusal_; }
    const api::AudioDeviceReport& report() const { return report_; }
    // Capture channels of the device in use as the engine listed it; 0 with
    // none running or not listed (the New Tracks input rule then is blind).
    int captureChannels() const;

signals:
    void changed();
    // The engine moved to another device than the one it reported before:
    // an operator's pick, not the first report nor the same device back after
    // it was lost (ADR-0274 offers tracks then).
    void deviceSwitched();

private:
    bool send(const char* command, const std::string& argument, const char* what);

    api::AudioDeviceReport report_;
    bool reported_ = false;
    int selected_ = -1;
    std::string last_running_;   // outlives a report with none in use
    QString refusal_;
    Send send_;
    Capability available_;
};

}  // namespace sonora::ui
