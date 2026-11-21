// SPDX-License-Identifier: GPL-3.0-or-later
#include "assistant_prefs_qt.h"

#include <QDir>
#include <QStandardPaths>
#include <QString>

namespace sonora::ui {
namespace {
const QString kEnabledKey = QStringLiteral("assistant/enabled");
const QString kModelKey = QStringLiteral("assistant/model");
}  // namespace

bool QSettingsAssistantPrefs::enabled() const {
    const QVariant v = store_.value(kEnabledKey);
    // Anything but a stored boolean is "off": opting in is never inferred.
    if (v.typeId() == QMetaType::Bool) return v.toBool();
    // An INI file hands a bool back as its text.
    return v.toString() == QLatin1String("true");
}

void QSettingsAssistantPrefs::set_enabled(bool on) { store_.setValue(kEnabledKey, on); }

std::string QSettingsAssistantPrefs::model() const {
    const QString name = store_.value(kModelKey).toString();
    return name.isEmpty() ? std::string(kDefaultAssistantModel) : name.toStdString();
}

void QSettingsAssistantPrefs::set_model(const std::string& name) {
    store_.setValue(kModelKey, QString::fromStdString(name));
}

QString default_assistant_key_file() {
    const QString env = qEnvironmentVariable("SONORA_ASSISTANT_KEY_FILE");
    if (!env.isEmpty()) return env;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
        .filePath(QStringLiteral("sonora/assistant.key"));
}

}  // namespace sonora::ui
