// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone_share_host.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QQuickItem>
#include <QVariant>

#include "sonora/platform/ipc.h"

namespace sonora::ui {

QProcessPhone::QProcessPhone() {
    // The helper's stderr is not ours to show; its stdout is the protocol.
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    process_.setStandardErrorFile(QProcess::nullDevice());
    QObject::connect(&process_, &QProcess::readyReadStandardOutput, [this]() { drain(); });
    QObject::connect(&process_, &QProcess::finished, [this](int code, QProcess::ExitStatus) {
        drain();
        if (on_exit) on_exit(code);
    });
    QObject::connect(&process_, &QProcess::errorOccurred, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && on_exit) on_exit(-1);
    });
}

void QProcessPhone::start(const QString& program, const QStringList& arguments) {
    pending_.clear();
    process_.start(program, arguments);
}

void QProcessPhone::drain() {
    pending_ += process_.readAllStandardOutput();
    for (int nl = pending_.indexOf('\n'); nl >= 0; nl = pending_.indexOf('\n')) {
        const QString line = QString::fromUtf8(pending_.left(nl));
        pending_.remove(0, nl + 1);
        if (on_line) on_line(line);
    }
}

PhoneShareHost::PhoneShareHost(QQuickItem* root, const QString& engine_socket) {
    PhoneShareModel::Config config;
    config.program = QCoreApplication::applicationDirPath() + QStringLiteral("/sonora-phone");
    config.available = QFileInfo(config.program).isExecutable();
    config.endpoint = engine_socket.isEmpty() ? QString::fromStdString(platform::default_control_endpoint())
                                              : engine_socket;
    model_ = std::make_unique<PhoneShareModel>(std::move(config), std::make_unique<QProcessPhone>());
    if (root != nullptr) root->setProperty("phoneShare", QVariant::fromValue(static_cast<QObject*>(model_.get())));
}

}  // namespace sonora::ui
