// SPDX-License-Identifier: GPL-3.0-or-later
#include "meter_scale_object.h"

#include "meter_model.h"

namespace sonora::ui {

QList<qreal> MeterScale::marks() const {
    QList<qreal> out;
    for (float db : kScaleMarksDb) out << static_cast<qreal>(db);
    return out;
}

qreal MeterScale::floorDb() const { return static_cast<qreal>(kMeterFloorDb); }

qreal MeterScale::position(qreal db) const {
    return static_cast<qreal>(dbfs_to_fraction(static_cast<float>(db)));
}

qreal MeterScale::yOf(qreal db, qreal h) const {
    return static_cast<qreal>(meter_y_of_db(static_cast<float>(db), static_cast<float>(h)));
}

QColor MeterScale::zoneColour(qreal db) const {
    return QColor::fromRgba(meter_zone_argb(static_cast<float>(db)));
}

QString MeterScale::markText(qreal db) const {
    return QString::number(static_cast<int>(db));
}

}  // namespace sonora::ui
