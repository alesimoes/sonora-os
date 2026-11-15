// SPDX-License-Identifier: GPL-3.0-or-later
#include "roll_drag.h"

#include <cmath>

namespace sonora::ui {

int RollDrag::side(double dx) const { return dx < 0 ? -1 : (dx > 0 ? 1 : 0); }

double RollDrag::seconds(double dx, double pixelsPerSecond) const {
    if (!(pixelsPerSecond > 0.0) || !std::isfinite(dx)) return 0.0;
    return std::fabs(dx) / pixelsPerSecond;
}

QString RollDrag::text(double dx, double pixelsPerSecond) const {
    if (side(dx) == 0 || !(pixelsPerSecond > 0.0)) return QString();
    return QString::number(std::round(seconds(dx, pixelsPerSecond) * 10.0) / 10.0, 'f', 1);
}

}  // namespace sonora::ui
