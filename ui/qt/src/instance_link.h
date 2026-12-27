// SPDX-License-Identifier: GPL-3.0-or-later
//
// One Sonora: a double click on a session while it runs reaches the window
// that is open. The launcher starts a second sonora-ui with --hand-over FILE,
// which gives the path to the first over a local socket beside the engine's
// and exits; the first answers "ok" once it has the path. Nothing is opened
// here (instance_host.h decides that).
//
// The message is three texts, each ended by a NUL: the magic, the desktop's
// activation token (Wayland lets a window come to the front only with one)
// and the path, which may be empty: just show the window.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <functional>
#include <memory>

class QLocalServer;

namespace sonora::ui {

struct HandOver {
    QString file;
    QByteArray token;
};

// "ui.sock" in the folder of the engine's socket.
QString instance_socket_path(const QString& engine_socket);

class InstanceServer : public QObject {
    Q_OBJECT
public:
    using OnRequest = std::function<void(const HandOver&)>;
    explicit InstanceServer(OnRequest on_request, QObject* parent = nullptr);
    ~InstanceServer() override;

    // False when another window already answers at `path`, or it cannot be
    // listened on. A socket left by one that died is replaced.
    bool listen(const QString& path);

private:
    void accept();

    OnRequest on_request_;
    std::unique_ptr<QLocalServer> server_;
};

// Blocks for a few seconds at most. True once the other side has the path.
bool send_hand_over(const QString& path, const HandOver& what);

// The --hand-over command, before any window or display: the exit status, or
// -1 when the command line does not ask for it.
int hand_over_main(int argc, char** argv);

}  // namespace sonora::ui
