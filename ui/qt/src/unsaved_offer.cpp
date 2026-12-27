// SPDX-License-Identifier: GPL-3.0-or-later
#include "unsaved_offer.h"

#include <QSettings>
#include <QStringList>
#include <QVariantMap>
#include <string>

#include "session_model.h"

namespace sonora::ui {

namespace {
const QString kDismissedKey = QStringLiteral("session/dismissedRecoveries");
constexpr int kMaxDismissed = 50;

QSettings settings() { return QSettings(QStringLiteral("Sonora"), QStringLiteral("sonora-ui")); }
}  // namespace

bool QSettingsDismissedOffers::holds(const QString& key) const {
    return settings().value(kDismissedKey).toStringList().contains(key);
}

void QSettingsDismissedOffers::add(const QString& key) {
    QSettings s = settings();
    QStringList keys = s.value(kDismissedKey).toStringList();
    keys.removeAll(key);
    keys.prepend(key);
    s.setValue(kDismissedKey, QStringList(keys.mid(0, kMaxDismissed)));
}

UnsavedOffer::UnsavedOffer(SessionModel& session, DismissedOffers& dismissed, QObject* parent)
    : QObject(parent), session_(session), dismissed_(dismissed) {
    // Opened from File > Open meanwhile: the folder is the engine's now.
    connect(&session_, &SessionModel::engineFolderChanged, this, [this]() {
        if (!folder_.isEmpty()) look();
    });
}

QString UnsavedOffer::text() const {
    if (folder_.isEmpty()) return QString();
    return QStringLiteral("%1 was never saved. Recover it as autosaved on %2?").arg(name_, date_);
}

void UnsavedOffer::look() {
    qint64 newest = 0;
    QVariantMap found;
    QString key;
    for (const QVariant& v : session_.unsavedRecordingList()) {
        const QVariantMap m = v.toMap();
        const QString autosave = m.value(QStringLiteral("autosave")).toString();
        const qint64 at = m.value(QStringLiteral("modified")).toLongLong();
        if (autosave.isEmpty() || m.value(QStringLiteral("current")).toBool() || at <= newest) continue;
        // With its time: the same folder autosaved later is another offer.
        const QString k = autosave + QLatin1Char('|') + QString::number(at);
        if (dismissed_.holds(k)) continue;
        newest = at;
        found = m;
        key = k;
    }
    name_ = found.value(QStringLiteral("name")).toString();
    folder_ = found.value(QStringLiteral("folder")).toString();
    date_ = found.value(QStringLiteral("date")).toString();
    key_ = key;
    problem_.clear();
    emit changed();
}

void UnsavedOffer::recover() {
    if (folder_.isEmpty()) return;
    std::string why;
    // A fresh engine reads as modified though it has nothing to lose
    // (SessionLaunch::attempt()); anything else keeps its edits.
    if (session_.openRecordingFolder(folder_, session_.engineIsFresh(), why)) {
        clear();
        return;
    }
    problem_ = QStringLiteral("Not recovered: ") + QString::fromStdString(why);
    emit changed();
}

void UnsavedOffer::dismiss() {
    if (!key_.isEmpty()) dismissed_.add(key_);
    clear();
}

void UnsavedOffer::clear() {
    if (folder_.isEmpty()) return;
    name_.clear();
    folder_.clear();
    date_.clear();
    key_.clear();
    problem_.clear();
    emit changed();
}

}  // namespace sonora::ui
