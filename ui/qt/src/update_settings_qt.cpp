// SPDX-License-Identifier: GPL-3.0-or-later
#include "update_settings_qt.h"

#include <utility>

#include "sonora/update/config.h"

namespace sonora::ui {

using update::UpdateLevel;

QSettingsUpdateSettings::QSettingsUpdateSettings(std::string admin_config)
    : admin_config_(std::move(admin_config)) {}

UpdateLevel QSettingsUpdateSettings::level() const {
    if (!asked()) return UpdateLevel::Off;
    const int v = store_.value(QStringLiteral("update/level"), 0).toInt();
    if (v == static_cast<int>(UpdateLevel::Notify)) return UpdateLevel::Notify;
    if (v == static_cast<int>(UpdateLevel::Download)) return UpdateLevel::Download;
    return UpdateLevel::Off;
}

void QSettingsUpdateSettings::set_level(UpdateLevel level) {
    store_.setValue(QStringLiteral("update/level"), static_cast<int>(level));
    store_.setValue(QStringLiteral("update/asked"), true);
}

bool QSettingsUpdateSettings::asked() const {
    return store_.value(QStringLiteral("update/asked"), false).toBool();
}

std::string QSettingsUpdateSettings::base_url() const {
    const std::string user = store_.value(QStringLiteral("update/baseUrl")).toString().toStdString();
    return update::resolve_base_url(update::read_admin_config(admin_config_), user, update::build_base_url());
}

uint64_t QSettingsUpdateSettings::last_check() const {
    return store_.value(QStringLiteral("update/lastCheck"), 0).toULongLong();
}

void QSettingsUpdateSettings::set_last_check(uint64_t unix_s) {
    store_.setValue(QStringLiteral("update/lastCheck"), static_cast<qulonglong>(unix_s));
}

}  // namespace sonora::ui
