// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_preset_files.h"

#include <QFile>
#include <QString>

#include "sonora/platform/file.h"

namespace sonora::ui {

bool factory_param_presets(const std::string& native, std::string& bytes) {
    QFile file(QStringLiteral(":/sonora/plugin-presets/%1/presets.json").arg(QString::fromStdString(native)));
    if (!file.open(QIODevice::ReadOnly)) return false;
    bytes = file.readAll().toStdString();
    return true;
}

std::string user_param_preset_root() {
    const std::string dir = platform::user_data_dir();
    return dir.empty() ? std::string() : dir + "/plugin-presets";
}

}  // namespace sonora::ui
