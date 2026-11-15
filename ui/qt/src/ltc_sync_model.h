// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync window's model (Setup > Sync, ADR-0124 amendment of 2026-11-15;
// protocol 79): the LTC settings the operator picks, sent as sync.ltc.set,
// and the engine's LtcSync event read back as the settings in force, the
// status (locked, free-wheel, no signal...), the timecode and a refusal held
// until the next accepted request. The engine is the authority: the picks
// follow every event, so the window never shows a setting the engine did
// not take.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <QObject>
#include <QString>
#include <QStringList>

#include "sonora/api/ltc_sync.h"

namespace sonora::ui {

class LtcSyncModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    // Whether the engine implements sync.ltc.set; false: the window says so.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(int inputCount READ inputCount NOTIFY changed)
    Q_PROPERTY(int outputCount READ outputCount NOTIFY changed)
    Q_PROPERTY(QStringList rates READ rates CONSTANT)
    // The picks: 0 off, 1 chase, 2 generate; an index into `rates`; ports
    // from 1.
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(int rate READ rate WRITE setRate NOTIFY changed)
    Q_PROPERTY(int input READ input WRITE setInput NOTIFY changed)
    Q_PROPERTY(int output READ output WRITE setOutput NOTIFY changed)
    // Whether the picks differ from what the engine runs.
    Q_PROPERTY(bool edited READ edited NOTIFY changed)
    // What the engine runs, in words ("Chase 25 fps from in_3").
    Q_PROPERTY(QString inForce READ inForce NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    // locked, freewheel, searching, nosignal, generating, idle or off, for
    // the lamp's colour.
    Q_PROPERTY(QString statusKind READ statusKind NOTIFY changed)
    Q_PROPERTY(QString timecode READ timecode NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)
    // What the tap saw go wrong lately (absent input, dropped samples, a dry
    // output), in words; empty when nothing did.
    Q_PROPERTY(QString trouble READ trouble NOTIFY changed)

public:
    // The request's seq, or 0 when it could not be sent.
    using Send = std::function<uint64_t(const std::string& argument)>;

    explicit LtcSyncModel(QObject* parent = nullptr) : QObject(parent) {}

    void set_sender(Send send) { send_ = std::move(send); }
    // From the engine's Hello.
    void set_engine(bool implements_sync, uint32_t inputs, uint32_t outputs);
    // Every LtcSync event, in order.
    void on_event(const api::EngineEvent& event);

    // Sends the picks. False when nothing was sent; refusal() says why.
    Q_INVOKABLE bool apply();
    // Back to what the engine runs.
    Q_INVOKABLE void revert();
    Q_INVOKABLE void toggleOpen() { setOpen(!open_); }

    bool open() const { return open_; }
    void setOpen(bool on);
    bool available() const { return available_; }
    int inputCount() const { return static_cast<int>(inputs_); }
    int outputCount() const { return static_cast<int>(outputs_); }
    QStringList rates() const;
    int mode() const { return static_cast<int>(picks_.mode); }
    int rate() const { return static_cast<int>(picks_.rate); }
    int input() const { return static_cast<int>(picks_.input); }
    int output() const { return static_cast<int>(picks_.output); }
    void setMode(int mode);
    void setRate(int rate);
    void setInput(int input);
    void setOutput(int output);
    bool edited() const;
    QString inForce() const;
    QString status() const;
    QString statusKind() const;
    QString timecode() const;
    QString refusal() const { return refusal_; }
    QString trouble() const { return QString::fromStdString(api::ltc_trouble_text(report_.trouble)); }

    // What apply() sends for the picks.
    std::string argument() const { return api::format_ltc_sync(picks_); }
    const api::LtcSyncReport& report() const { return report_; }

signals:
    void openChanged();
    void changed();

private:
    void hold(const QString& why);
    // The picks are full settings: a chase keeps an output to come back to.
    api::LtcSyncSettings picks_;
    api::LtcSyncReport report_;
    Send send_;
    QString refusal_;
    uint32_t inputs_ = 0;
    uint32_t outputs_ = 0;
    bool available_ = false;
    bool open_ = false;
    bool heard_ = false;
};

}  // namespace sonora::ui
