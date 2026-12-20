// SPDX-License-Identifier: GPL-3.0-or-later
//
// The faceplate's access to stereo_lock_layout.h: the ribbon's mapping and
// the texts, as methods QML can call, so the panel keeps no second copy of
// the formulas. Holds no state.
#pragma once

#include <QObject>
#include <QString>

namespace sonora::ui {

class StereoLockMath : public QObject {
    Q_OBJECT
    // The `which` of curveId(): the four floats of a band, as the processor publishes them.
    Q_PROPERTY(int balanceIn READ balanceIn CONSTANT)
    Q_PROPERTY(int balanceOut READ balanceOut CONSTANT)
    Q_PROPERTY(int corrIn READ corrIn CONSTANT)
    Q_PROPERTY(int corrOut READ corrOut CONSTANT)

public:
    explicit StereoLockMath(QObject* parent = nullptr) : QObject(parent) {}

    int balanceIn() const;
    int balanceOut() const;
    int corrIn() const;
    int corrOut() const;
    // The id of the telemetry curve of one reading (balanceIn ...); its point `band` is that band's value.
    Q_INVOKABLE QString curveId(int which) const;
    // The parameter key of a band's control (balance, max, target, amount) and of a crossover marker (0..4).
    Q_INVOKABLE QString bandKey(int band, const QString& what) const;
    Q_INVOKABLE QString xoverKey(int marker) const;
    Q_INVOKABLE double hzOfPosition(double position) const;
    Q_INVOKABLE double positionOfHz(double hz) const;
    // The frequency a marker dragged to `wantedHz` takes between its neighbours (0: none).
    Q_INVOKABLE double markerHz(double wantedHz, double lowerHz, double upperHz) const;
    // The ribbon is 20 Hz - 20 kHz over 1104 px (368 per decade), starting at x = 48.
    Q_INVOKABLE double xOfHz(double hz) const;
    Q_INVOKABLE double hzOfX(double x) const;
    Q_INVOKABLE QString hzText(double hz) const;
    Q_INVOKABLE QString rangeText(double lowHz, double highHz) const;
};

}  // namespace sonora::ui
