// SPDX-License-Identifier: GPL-3.0-or-later
#include "panel_settings_qt.h"

#include <QSettings>
#include <QString>

namespace sonora::ui {

namespace {

QString flat(const std::string& s) {
    QString q = QString::fromStdString(s);
    q.replace(QLatin1Char('/'), QLatin1Char('|'));
    return q;
}

// A catalog id can be a URI: its slashes would nest groups, so they are flattened.
QString section_key(const std::string& kind, const std::string& section) {
    return QStringLiteral("insertPanel/") + flat(kind) + QLatin1Char('/') + flat(section);
}

}  // namespace

int QSettingsPanelSettings::width() const {
    return clamp_panel_width(store_.value(QStringLiteral("insertPanel/width"), kPanelDefaultWidth).toInt());
}

void QSettingsPanelSettings::set_width(int width) {
    store_.setValue(QStringLiteral("insertPanel/width"), clamp_panel_width(width));
}

bool QSettingsPanelSettings::collapsed(const std::string& kind, const std::string& section) const {
    return store_.value(section_key(kind, section), false).toBool();
}

void QSettingsPanelSettings::set_collapsed(const std::string& kind, const std::string& section, bool collapsed) {
    store_.setValue(section_key(kind, section), collapsed);
}

}  // namespace sonora::ui
