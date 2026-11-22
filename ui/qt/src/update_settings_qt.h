// SPDX-License-Identifier: GPL-3.0-or-later
//
// The user's update choices in QSettings (update/level, update/asked,
// update/baseUrl, update/lastCheck), beside the rest of the interface's
// settings. The base URL resolves as ADR-0344 section 6 says: the
// administrator's file, then the user's value, then the build's.
#pragma once

#include <QSettings>
#include <string>

#include "sonora/update/settings.h"

namespace sonora::ui {

// The administrator's file; an empty base_url there disables the check.
inline constexpr const char* kUpdateAdminConfig = "/etc/sonora/update.conf";

class QSettingsUpdateSettings final : public update::UpdateSettings {
public:
    explicit QSettingsUpdateSettings(std::string admin_config = kUpdateAdminConfig);
    update::UpdateLevel level() const override;
    void set_level(update::UpdateLevel level) override;
    bool asked() const override;
    std::string base_url() const override;
    uint64_t last_check() const override;
    void set_last_check(uint64_t unix_s) override;

private:
    std::string admin_config_;
    mutable QSettings store_{QStringLiteral("Sonora"), QStringLiteral("sonora-ui")};
};

}  // namespace sonora::ui
