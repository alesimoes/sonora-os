// SPDX-License-Identifier: GPL-3.0-or-later
//
// Wires PhoneShareModel (ADR-0361) to a real QProcess and hands it to
// Main.qml as `phoneShare`. The helper is looked for beside the running
// binary; without it the Setup menu row stays hidden.
#pragma once

#include <QProcess>
#include <QString>
#include <memory>

#include "phone_share_model.h"

class QQuickItem;

namespace sonora::ui {

class QProcessPhone final : public PhoneProcess {
public:
    QProcessPhone();
    void start(const QString& program, const QStringList& arguments) override;
    void write_line(const QString& line) override { process_.write(line.toUtf8() + '\n'); }
    void close_input() override { process_.closeWriteChannel(); }
    void kill() override { process_.kill(); }
    bool running() const override { return process_.state() != QProcess::NotRunning; }

private:
    void drain();

    QProcess process_;
    QByteArray pending_;
};

class PhoneShareHost {
public:
    // `engine_socket` empty: the platform's default control endpoint.
    PhoneShareHost(QQuickItem* root, const QString& engine_socket);
    PhoneShareHost(const PhoneShareHost&) = delete;
    PhoneShareHost& operator=(const PhoneShareHost&) = delete;

private:
    std::unique_ptr<PhoneShareModel> model_;
};

}  // namespace sonora::ui
