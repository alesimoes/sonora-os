// SPDX-License-Identifier: GPL-3.0-or-later
//
// The alarm thresholds in the user's settings ("loudnessMonitor/..."): the
// operator's, kept across sessions, not part of any session (ADR-0354 s.6).
#pragma once

#include <QSettings>

#include "loudness/loudness_alarms.h"

namespace sonora::ui {

class QSettingsAlarmStore final : public AlarmSettingsStore {
public:
    AlarmThresholds load() const override;
    void save(const AlarmThresholds& t) override;

private:
    mutable QSettings store_{QStringLiteral("Sonora"), QStringLiteral("sonora-ui")};
};

}  // namespace sonora::ui
