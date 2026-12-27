// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Preferences > Play through (ADR-0248, amendment of 2026-12-27): the
// device the outputs play on, apart from the one recorded from. The list is
// the engine's AudioDevices event, those with outputs; what is chosen and
// what plays now are its AudioOutput event, never the interface's own guess.
// A pick is asked of the engine at once; a refused one leaves the engine's
// choice shown and holds the reason until the next pick.
//
// Context property `audioOutput`. With an engine that does not announce
// "audio.output" the row is not shown.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/audio_device.h"
#include "sonora/api/audio_output.h"

namespace sonora::ui {

class AudioOutputControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QStringList choices READ choices NOTIFY changed)
    Q_PROPERTY(int chosenIndex READ chosenIndex NOTIFY changed)
    Q_PROPERTY(QString stateText READ stateText NOTIFY changed)
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)

public:
    // As AudioDeviceControls'.
    using Send = std::function<uint64_t(const std::string& command, const std::string& argument)>;
    using Capability = std::function<bool()>;

    explicit AudioOutputControls(QObject* parent = nullptr) : QObject(parent) {}
    void set_link(Send send, Capability available) {
        send_ = std::move(send);
        available_ = std::move(available);
        emit changed();
    }

    void on_devices(const api::AudioDeviceReport& report);
    void on_report(const api::AudioOutputReport& report);

    // `index` into choices(). False, with refusal() saying why, when nothing
    // was sent.
    Q_INVOKABLE bool pick(int index);

    bool available() const { return available_ && available_(); }
    // The automatic choice, the desktop's output, then every device with
    // outputs, and the chosen one while it is away.
    QStringList choices() const;
    int chosenIndex() const;
    // The chosen device is away and another plays meanwhile.
    bool waiting() const;
    QString stateText() const;
    const QString& refusal() const { return refusal_; }

signals:
    void changed();

private:
    // Of choices(), in its order; the first is empty, the second "@system".
    std::vector<std::string> ids() const;

    std::vector<std::string> outputs_;
    api::AudioOutputReport report_;
    QString refusal_;
    Send send_;
    Capability available_;
};

}  // namespace sonora::ui
