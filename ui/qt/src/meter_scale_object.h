// SPDX-License-Identifier: GPL-3.0-or-later
//
// The meter scale as QML sees it (ui.meter_notation, ADR-0298): the marks,
// the position of a level on the bar and its colour zone, all read from
// meter_model.h. QML draws ticks from this and repeats no number or colour.
#pragma once

#include <QColor>
#include <QList>
#include <QObject>

namespace sonora::ui {

class MeterScale : public QObject {
    Q_OBJECT
    Q_PROPERTY(QList<qreal> marks READ marks CONSTANT)
    Q_PROPERTY(qreal floorDb READ floorDb CONSTANT)

public:
    explicit MeterScale(QObject* parent = nullptr) : QObject(parent) {}

    QList<qreal> marks() const;
    qreal floorDb() const;
    // 0 at the floor, 1 at 0 dBFS (dbfs_to_fraction).
    Q_INVOKABLE qreal position(qreal db) const;
    // y of `db` on a bar of height h, as the bar's own marks sit.
    Q_INVOKABLE qreal yOf(qreal db, qreal h) const;
    Q_INVOKABLE QColor zoneColour(qreal db) const;
    // The text of a mark: "0", "-6", ... the same on every meter.
    Q_INVOKABLE QString markText(qreal db) const;
};

}  // namespace sonora::ui
