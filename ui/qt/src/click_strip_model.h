// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click's strip in the Mix window (ADR-0355): its fader, its mute and the
// output it plays on. It reads the replica's settings.click (the engine does
// not mirror it in the state block, as the session key) and changes it only
// by the three engine commands click.set_level, click.toggle_mute and
// click.set_output, so the strip, a key map and a script all go one way and
// the engine's refusal is the one the operator sees. The settings are mix
// state: no edit-undo step, as a fader's (ADR-0022 section 3).
//
// Outputs offered: the Master and the device's own outputs and pairs
// (hw_outputs.h). An aux bus is never offered: the engine mixes the click
// after the graph and cannot feed one.
#pragma once

#include <functional>

#include <QObject>
#include <QString>
#include <QVariantList>

#include "hw_outputs.h"
#include "sonora/model/click_bus.h"

namespace sonora::ui {

class ClickModel : public QObject {
    Q_OBJECT
    // False on an engine that does not implement the click commands: the
    // strip is then not shown rather than shown dead.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // -144 and below is -inf; the readout is gainText.
    Q_PROPERTY(double gainDb READ gainDb NOTIFY changed)
    Q_PROPERTY(QString gainText READ gainText NOTIFY changed)
    Q_PROPERTY(bool muted READ muted NOTIFY changed)
    Q_PROPERTY(bool onMaster READ onMaster NOTIFY changed)
    // What the Out button says: "Master", "Out 1-2", "Out 3", "Out 9 (missing)".
    Q_PROPERTY(QString outputLabel READ outputLabel NOTIFY changed)
    // The route is on outputs the connected device lacks: the click plays nowhere.
    Q_PROPERTY(bool outputMissing READ outputMissing NOTIFY changed)
    Q_PROPERTY(QString outputNotice READ outputNotice NOTIFY changed)
    // [{label, argument, current, section}]: the Master ("main") first, then
    // every device output and pair ("output"). `argument` is what
    // click.set_output takes.
    Q_PROPERTY(QVariantList choices READ choices NOTIFY changed)
    Q_PROPERTY(bool chooserOpen READ chooserOpen NOTIFY chooserChanged)

public:
    struct Hooks {
        // Sends an engine command with its argument (ShellModel::invokeWith).
        std::function<bool(const QString& command, const QString& argument)> send;
        // Whether this build can run the command (ShellModel::implemented).
        std::function<bool(const QString& command)> implemented;
        // The document's click strip.
        std::function<const model::ClickBus&()> settings;
        // The connected device's outputs, asked each time the list is built.
        std::function<DeviceOutputs()> device;
        // A refusal the operator must see: held, not the status line.
        std::function<void(const QString& why)> refuse;
    };

    explicit ClickModel(Hooks hooks, QObject* parent = nullptr);

    bool available() const;
    double gainDb() const;
    QString gainText() const;
    bool muted() const { return click().mute; }
    bool onMaster() const { return click().hardware == model::kClickOnMaster; }
    QString outputLabel() const;
    bool outputMissing() const;
    QString outputNotice() const;
    QVariantList choices() const;
    bool chooserOpen() const { return chooser_open_; }

    // The document or the device changed.
    Q_INVOKABLE void refresh();

    // A drag of the fader: the press, each move, the release. `dy` is pixels
    // (positive down) over a fader whose travel is `travel` pixels; the
    // travel runs from -inf to +6 dB on the taper's own curve.
    Q_INVOKABLE void beginRide();
    Q_INVOKABLE void faderDrag(qreal dy, qreal travel, bool fine);
    Q_INVOKABLE void endRide();
    // 0 (bottom, -inf) .. 1 (top, +6 dB): where the cap stands for `db`.
    Q_INVOKABLE qreal position(qreal db) const;
    // What the operator typed in the readout; false (and a held refusal) when
    // it is not a level from -inf to +6 dB.
    Q_INVOKABLE bool setLevelText(const QString& text);
    Q_INVOKABLE void resetLevel();
    Q_INVOKABLE void toggleMute();

    Q_INVOKABLE void openChooser();
    Q_INVOKABLE void closeChooser();
    // The index into `choices`; false when it is not one.
    Q_INVOKABLE bool chooseItem(int index);

signals:
    void changed();
    void chooserChanged();

private:
    const model::ClickBus& click() const;
    bool send(const char* command, const QString& argument);
    bool sendLevel(float db);
    void refuse(const QString& why) const;

    Hooks hooks_;
    bool chooser_open_ = false;
    bool riding_ = false;
    float ride_db_ = 0.0f;
};

}  // namespace sonora::ui
