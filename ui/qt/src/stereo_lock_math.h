// SPDX-License-Identifier: GPL-3.0-or-later
//
// The faceplate's access to stereo_lock_layout.h: the ribbon's mapping and
// the texts, as methods QML can call, so the panel keeps no second copy of
// the formulas. Holds no state.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

namespace sonora::ui {

class StereoLockMath : public QObject {
    Q_OBJECT
    // The `which` of curveId(): one curve a unit, as the processor publishes them.
    Q_PROPERTY(int balance READ balance CONSTANT)
    Q_PROPERTY(int correlation READ correlation CONSTANT)
    Q_PROPERTY(int width READ width CONSTANT)
    Q_PROPERTY(int reduction READ reduction CONSTANT)

public:
    explicit StereoLockMath(QObject* parent = nullptr) : QObject(parent) {}

    int balance() const;
    int correlation() const;
    int width() const;
    int reduction() const;
    // The id of a telemetry curve and the point of one band in one of its
    // series (0 in, 1 out, 2 applied; for the reduction 0 mid, 1 side).
    Q_INVOKABLE QString curveId(int which) const;
    Q_INVOKABLE int point(int series, int band) const;
    // The parameter key of a band's control and of a crossover marker (0..4).
    Q_INVOKABLE QString bandKey(int band, const QString& what) const;
    // Every key the panel carries.
    Q_INVOKABLE QStringList keys() const;
    // For a band's key, the same control of the other five; empty for SOLO and any other key.
    Q_INVOKABLE QStringList otherBands(const QString& key) const;
    // The new law's positions for the old law's (stereo_lock_layout.h).
    Q_INVOKABLE double convertedAttack(double position) const;
    Q_INVOKABLE double convertedRelease(double position) const;
    Q_INVOKABLE double convertedRange(double position) const;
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
