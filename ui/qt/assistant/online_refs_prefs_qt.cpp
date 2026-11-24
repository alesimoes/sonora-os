// SPDX-License-Identifier: GPL-3.0-or-later
#include "online_refs_prefs_qt.h"

namespace sonora::ui {
namespace {
const QString kEnabled = QStringLiteral("online_references/enabled");
const QString kAckVersion = QStringLiteral("online_references/ack_version");
const QString kAckDate = QStringLiteral("online_references/ack_date");
const QString kKeepAudio = QStringLiteral("online_references/keep_audio");
const QString kYtdlpPath = QStringLiteral("online_references/ytdlp_path");

bool stored_true(const QVariant& v) {
    if (v.typeId() == QMetaType::Bool) return v.toBool();
    return v.toString() == QLatin1String("true");
}
}  // namespace

// An INI file hands a bool back as its text; anything else is off.
bool QSettingsOnlineRefsPrefs::enabled() const { return stored_true(store_.value(kEnabled)); }
void QSettingsOnlineRefsPrefs::set_enabled(bool on) { store_.setValue(kEnabled, on); }

int QSettingsOnlineRefsPrefs::ack_version() const {
    bool ok = false;
    const int v = store_.value(kAckVersion).toInt(&ok);
    return ok && v > 0 ? v : 0;
}
std::string QSettingsOnlineRefsPrefs::ack_date() const { return store_.value(kAckDate).toString().toStdString(); }
void QSettingsOnlineRefsPrefs::set_ack(int version, const std::string& date) {
    store_.setValue(kAckVersion, version);
    store_.setValue(kAckDate, QString::fromStdString(date));
}

bool QSettingsOnlineRefsPrefs::keep_audio() const { return stored_true(store_.value(kKeepAudio)); }
void QSettingsOnlineRefsPrefs::set_keep_audio(bool on) { store_.setValue(kKeepAudio, on); }

std::string QSettingsOnlineRefsPrefs::ytdlp_path() const { return store_.value(kYtdlpPath).toString().toStdString(); }
void QSettingsOnlineRefsPrefs::set_ytdlp_path(const std::string& path) {
    store_.setValue(kYtdlpPath, QString::fromStdString(path));
}

}  // namespace sonora::ui
