// SPDX-License-Identifier: GPL-3.0-or-later
#include "update_host.h"

#include <QDir>
#include <QQuickItem>
#include <QStandardPaths>
#include <QVariant>
#include <cstring>

#include "session_model.h"
#include "shell_model.h"
#include "sonora/update/config.h"
#include "sonora/update/ed25519.h"
#include "sonora/version.h"
#include "update_service_qt.h"

namespace sonora::ui {

namespace {

// The artifact a channel installs from; dev and tgz have none.
std::string artifact_kind(const char* channel) {
    if (std::strcmp(channel, "deb") == 0) return update::kArtifactDeb;
    if (std::strcmp(channel, "windows") == 0) return update::kArtifactWindowsInstaller;
    if (std::strcmp(channel, "image") == 0) return update::kArtifactImageBundle;
    return {};
}

const char* build_arch() {
#if defined(__x86_64__) || defined(_M_X64)
    return "amd64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#else
    return "unknown";
#endif
}

}  // namespace

update::Activity ShellActivityGate::activity() const {
    const QString t = shell_.transportText();
    if (shell_.recording() || t == QLatin1String("REC")) return update::Activity::Recording;
    if (t == QLatin1String("PLAY")) return update::Activity::Playing;
    if (shell_.stale() || (t != QLatin1String("STOP") && t != QLatin1String("READY")))
        return update::Activity::Unknown;
    if (session_.dirty()) return update::Activity::UnsavedChanges;
    return update::Activity::Idle;
}

UpdateHost::UpdateHost(QQuickItem* root, ShellModel& shell, SessionModel& session) : gate_(shell, session) {
    UpdateServiceConfig config;
    config.checker.running_version = version::version();
    config.checker.channel = "stable";
    config.checker.artifact_kind = artifact_kind(version::channel());
    config.checker.arch = build_arch();
    config.keys = update::parse_public_keys(update::build_public_keys());
    config.download_dir =
        (QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/updates"))
            .toStdString();
    const bool configured = !config.keys.empty() && !settings_.base_url().empty() &&
                            std::strcmp(version::channel(), "dev") != 0;
    model_ = std::make_unique<UpdateModel>(settings_, gate_,
                                           std::make_unique<ThreadedUpdateService>(std::move(config)), configured);
    UpdateModel* model = model_.get();
    QObject::connect(&shell, &ShellModel::transportChanged, model, [model] { model->gateMoved(); });
    QObject::connect(&session, &SessionModel::sessionChanged, model, [model] { model->gateMoved(); });
    if (root != nullptr) root->setProperty("updateModel", QVariant::fromValue(static_cast<QObject*>(model)));
    model->start();
}

UpdateHost::~UpdateHost() = default;

}  // namespace sonora::ui
