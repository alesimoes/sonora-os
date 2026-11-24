// SPDX-License-Identifier: GPL-3.0-or-later
#include "update_model.h"

#include <QMetaObject>
#include <QThread>
#include <utility>

namespace sonora::ui {

using update::Activity;
using update::CheckStatus;
using update::UpdateLevel;

namespace {

QString busy_reason(Activity a) {
    switch (a) {
    case Activity::Idle: return {};
    case Activity::Recording: return QStringLiteral("Sonora is recording: stop first.");
    case Activity::Playing: return QStringLiteral("Sonora is playing: stop first.");
    case Activity::UnsavedChanges: return QStringLiteral("The session has unsaved changes: save first.");
    case Activity::Unknown: break;
    }
    return QStringLiteral("Sonora cannot tell whether it is busy, so it will not install now.");
}

}  // namespace

UpdateModel::UpdateModel(update::UpdateSettings& settings, const update::ActivityGate& gate,
                         std::unique_ptr<UpdateService> service, bool configured, QObject* parent)
    : QObject(parent),
      settings_(settings),
      gate_(gate),
      service_(std::move(service)),
      configured_(configured),
      state_(configured ? State::Off : State::NotConfigured) {}

// The service goes first: its thread may still be calling back.
UpdateModel::~UpdateModel() { service_.reset(); }

void UpdateModel::start() {
    if (!configured_ || settings_.level() == UpdateLevel::Off) return;
    runCheck(false);
}

void UpdateModel::post(std::function<void()> f) {
    if (QThread::currentThread() == thread()) {
        f();
        return;
    }
    QMetaObject::invokeMethod(this, std::move(f), Qt::QueuedConnection);
}

void UpdateModel::setState(State s) {
    state_ = s;
    emit changed();
}

void UpdateModel::runCheck(bool user_initiated) {
    if (!configured_) {
        setState(State::NotConfigured);
        return;
    }
    if (state_ == State::Checking || state_ == State::Downloading) return;
    setState(State::Checking);
    service_->check(user_initiated, settings_.base_url(), settings_.level(),
                    [this](update::CheckReport r, uint64_t at) {
                        post([this, r = std::move(r), at]() mutable { onReport(std::move(r), at); });
                    });
}

void UpdateModel::onReport(update::CheckReport report, uint64_t checked_at) {
    if (checked_at != 0) settings_.set_last_check(checked_at);
    if (state_ != State::Checking) return;   // cancelled, or the level went Off
    report_ = std::move(report);
    error_ = QString::fromStdString(report_.reason);
    switch (report_.status) {
    case CheckStatus::NotConfigured: setState(State::NotConfigured); return;
    case CheckStatus::Off: setState(State::Off); return;
    case CheckStatus::UpToDate: setState(State::UpToDate); return;
    case CheckStatus::Available: break;
    default: setState(State::Error); return;
    }
    setState(State::Available);
    if (settings_.level() == UpdateLevel::Download && canDownload()) download();
}

QString UpdateModel::state() const {
    switch (state_) {
    case State::Off: return QStringLiteral("off");
    case State::NotConfigured: return QStringLiteral("notConfigured");
    case State::Checking: return QStringLiteral("checking");
    case State::UpToDate: return QStringLiteral("upToDate");
    case State::Available: return QStringLiteral("available");
    case State::Downloading: return QStringLiteral("downloading");
    case State::Ready: return QStringLiteral("ready");
    case State::Error: return QStringLiteral("error");
    }
    return QStringLiteral("error");
}

QString UpdateModel::stateText() const {
    const auto& e = report_.evaluation;
    const QString expired =
        e.expired ? QStringLiteral(" Sonora could not confirm this is the latest: the update information has expired.")
                  : QString();
    switch (state_) {
    case State::Off: return QStringLiteral("Update checks are off.");
    case State::NotConfigured: return QStringLiteral("Updates are not configured for this build.");
    case State::Checking: return QStringLiteral("Checking for updates…");
    case State::UpToDate: return QStringLiteral("Sonora is up to date.") + expired;
    case State::Available: {
        QString t = QStringLiteral("Sonora %1 is available.").arg(latestVersion());
        if (e.revoked) t += QStringLiteral(" This version was withdrawn: update as soon as you can.");
        if (e.below_minimum) t += QStringLiteral(" This version is no longer supported.");
        if (!e.artifact) t += QStringLiteral(" There is no package for this installation; see the release notes.");
        return t + expired;
    }
    case State::Downloading:
        return QStringLiteral("Downloading Sonora %1… %2%").arg(latestVersion()).arg(qRound(progress_ * 100));
    case State::Ready:
        return QStringLiteral("Sonora %1 is downloaded and matches its signed manifest.").arg(latestVersion());
    case State::Error: return error_.isEmpty() ? QStringLiteral("The update check failed.") : error_;
    }
    return {};
}

bool UpdateModel::warning() const {
    const auto& e = report_.evaluation;
    return state_ == State::Error || e.revoked || e.expired || e.below_minimum;
}

void UpdateModel::setLevel(int level) {
    const UpdateLevel l = level == 1 ? UpdateLevel::Notify : level == 2 ? UpdateLevel::Download : UpdateLevel::Off;
    settings_.set_level(l);
    if (l == UpdateLevel::Off && state_ != State::NotConfigured) {
        service_->cancel();
        state_ = State::Off;
    }
    emit changed();
}

bool UpdateModel::canDownload() const {
    return (state_ == State::Available) && report_.evaluation.artifact.has_value() &&
           !report_.evaluation.expired;
}

QString UpdateModel::installBlockedReason() const { return busy_reason(gate_.activity()); }

void UpdateModel::checkNow() { runCheck(true); }

void UpdateModel::answerFirstRun(int level) {
    setLevel(level);
    start();
}

void UpdateModel::download() {
    if (!canDownload()) return;
    progress_ = 0.0;
    setState(State::Downloading);
    service_->download(
        *report_.evaluation.artifact, report_.manifest.latest.version,
        [this](uint64_t received, uint64_t total) { post([this, received, total] { onProgress(received, total); }); },
        [this](bool ok, std::string why, std::string path) {
            post([this, ok, why = std::move(why), path = std::move(path)]() mutable {
                onDownloaded(ok, std::move(why), std::move(path));
            });
        });
}

void UpdateModel::onProgress(uint64_t received, uint64_t total) {
    if (state_ != State::Downloading || total == 0) return;
    progress_ = static_cast<double>(received) / static_cast<double>(total);
    emit changed();
}

void UpdateModel::onDownloaded(bool ok, std::string why, std::string path) {
    if (state_ != State::Downloading) return;   // cancelled meanwhile
    if (!ok) {
        error_ = QString::fromStdString(why);
        setState(State::Error);
        return;
    }
    package_path_ = std::move(path);
    progress_ = 1.0;
    setState(State::Ready);
}

void UpdateModel::cancel() {
    service_->cancel();
    if (state_ == State::Checking) setState(configured_ ? State::Off : State::NotConfigured);
    if (state_ == State::Downloading) setState(State::Available);
}

QString UpdateModel::install() {
    const QString busy = busy_reason(gate_.activity());
    if (!busy.isEmpty()) return busy;
    if (state_ != State::Ready) return QStringLiteral("There is no checked package to install.");
    return QStringLiteral("Installing from Sonora is not available yet. The checked package is at %1.")
        .arg(QString::fromStdString(package_path_));
}

}  // namespace sonora::ui
