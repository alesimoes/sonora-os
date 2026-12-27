// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip's high-pass and low-pass (ADR-0371) for QML: each track's
// TrackMix::filters as the document holds them, and what a hand on the
// strip's filter row does to them. Every change is one SetMix through the
// EditController, a strip setting like the fader: saved, no undo step
// (ADR-0009 §3). A knob drag applies a SetMix per step, as a ride without
// a live path does; the engine glides between them (no click).
//
// The knobs' taper is logarithmic over each filter's range (HPF 20 Hz to
// 2 kHz, LPF 1 to 20 kHz): norm() and hzAt() are that mapping, here so the
// QML and the tests use one.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

namespace sonora::ui {

class SessionModel;

class TrackFilterModel : public QObject {
    Q_OBJECT
    // Per display track: {audio, hpOn, hpHz, hpSteep, hpText, lpOn, lpHz,
    // lpSteep, lpText, trimDb, trimText, inverted, frozen}. A MIDI or instrument track has audio false and no
    // row on its strip (v1 filters an audio track's source).
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY changed)

public:
    explicit TrackFilterModel(SessionModel& session, QObject* parent = nullptr);

    QVariantList tracks() const;

    // In or out; what track.hpf.toggle / track.lpf.toggle do for a target.
    Q_INVOKABLE bool toggle(int track, bool high);
    // Clamped into the filter's range.
    Q_INVOKABLE bool setHz(int track, bool high, qreal hz);
    Q_INVOKABLE bool setSteep(int track, bool high, bool steep);
    // Alt-click on a knob: back to 80 Hz or 12 kHz.
    Q_INVOKABLE bool resetHz(int track, bool high);

    // The input trim, clamped to its range and step, and the phase switch
    // (ADR-0387).
    Q_INVOKABLE bool setTrim(int track, qreal db);
    Q_INVOKABLE bool togglePolarity(int track);

    Q_INVOKABLE qreal norm(bool high, qreal hz) const;
    Q_INVOKABLE qreal hzAt(bool high, qreal norm) const;
    // "80 Hz", "1.25 kHz", "12 kHz".
    Q_INVOKABLE QString hzText(qreal hz) const;

signals:
    void changed();

private:
    SessionModel& session_;
};

}  // namespace sonora::ui
