// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_restore.h"

#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include <string>
#include <utility>

#include "session_model.h"

namespace sonora::ui {

namespace {
const QString kLastKey = QStringLiteral("session/last");

QSettings settings() { return QSettings(QStringLiteral("Sonora"), QStringLiteral("sonora-ui")); }
}  // namespace

QString QSettingsLastSession::last() const { return settings().value(kLastKey).toString(); }

void QSettingsLastSession::set_last(const QString& file) {
    QSettings s = settings();
    s.setValue(kLastKey, file);
}

SessionLaunch::SessionLaunch(SessionModel& session, LastSessionStore& store, Ready ready,
                             QObject* parent)
    : QObject(parent), session_(session), store_(store), ready_(std::move(ready)) {
    // Only a session with a name: an Untitled one has nothing to come back to.
    connect(&session_, &SessionModel::lastSessionChanged, this, [this](const QString& file) {
        if (!file.isEmpty()) store_.set_last(file);
    });
}

LaunchOutcome SessionLaunch::attempt() {
    if (outcome_ != LaunchOutcome::Waiting) return outcome_;
    if (!ready_()) {
        if (attempts_left_ > 0 && --attempts_left_ == 0) outcome_ = LaunchOutcome::Abandoned;
        return outcome_;
    }
    const QString last = store_.last();
    if (!session_.prefReopenLast()) return outcome_ = LaunchOutcome::Disabled;
    if (last.isEmpty()) return outcome_ = LaunchOutcome::NoLast;
    // Never replace what the engine already has (a second interface, a
    // reconnect, a session someone else opened).
    if (!session_.engineIsFresh()) return outcome_ = LaunchOutcome::Attached;
    if (!QFileInfo(last).isFile()) {
        emit session_.notice(QStringLiteral("The last session, ") + last +
                             QStringLiteral(", is not there; starting a new session"));
        return outcome_ = LaunchOutcome::Missing;
    }
    std::string why;
    // `discard`: a fresh engine has no edits to lose, and its snapshot's
    // revision is not the placeholder's, so the window would read as modified.
    if (!session_.openSessionFile(last, true, why, session_.prefRestoreAutosave())) {
        // Held: the operator expected that session and must not find an empty
        // one without being told.
        emit session_.openNotice(last + QStringLiteral(" was not opened: ") +
                                 QString::fromStdString(why));
        return outcome_ = LaunchOutcome::Refused;
    }
    return outcome_ = LaunchOutcome::Opened;
}

void SessionLaunch::start_polling(int interval_ms, int max_attempts) {
    attempts_left_ = max_attempts;
    auto* timer = new QTimer(this);
    timer->setInterval(interval_ms);
    connect(timer, &QTimer::timeout, this, [this, timer]() {
        if (attempt() != LaunchOutcome::Waiting) {
            timer->stop();
            timer->deleteLater();
        }
    });
    timer->start();
}

}  // namespace sonora::ui
