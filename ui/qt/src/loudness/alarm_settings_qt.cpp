// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/alarm_settings_qt.h"

namespace sonora::ui {

namespace {
const QString kGroup = QStringLiteral("loudnessMonitor/");
}

AlarmThresholds QSettingsAlarmStore::load() const {
    const AlarmThresholds d;
    AlarmThresholds t;
    t.target_enabled = store_.value(kGroup + QStringLiteral("targetEnabled"), d.target_enabled).toBool();
    t.target_lufs = store_.value(kGroup + QStringLiteral("targetLufs"), d.target_lufs).toDouble();
    t.tolerance_lu = store_.value(kGroup + QStringLiteral("toleranceLu"), d.tolerance_lu).toDouble();
    t.ceiling_dbtp = store_.value(kGroup + QStringLiteral("ceilingDbtp"), d.ceiling_dbtp).toDouble();
    t.correlation_min = store_.value(kGroup + QStringLiteral("correlationMin"), d.correlation_min).toDouble();
    t.correlation_hold_ms =
        store_.value(kGroup + QStringLiteral("correlationHoldMs"), d.correlation_hold_ms).toInt();
    return t;
}

void QSettingsAlarmStore::save(const AlarmThresholds& t) {
    store_.setValue(kGroup + QStringLiteral("targetEnabled"), t.target_enabled);
    store_.setValue(kGroup + QStringLiteral("targetLufs"), t.target_lufs);
    store_.setValue(kGroup + QStringLiteral("toleranceLu"), t.tolerance_lu);
    store_.setValue(kGroup + QStringLiteral("ceilingDbtp"), t.ceiling_dbtp);
    store_.setValue(kGroup + QStringLiteral("correlationMin"), t.correlation_min);
    store_.setValue(kGroup + QStringLiteral("correlationHoldMs"), t.correlation_hold_ms);
}

}  // namespace sonora::ui
