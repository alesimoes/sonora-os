// SPDX-License-Identifier: GPL-3.0-or-later
#include "instance_link.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTimer>
#include <cstring>

namespace sonora::ui {

namespace {

constexpr const char* kMagic = "sonora-open 1";
constexpr const char* kTaken = "ok\n";
constexpr int kConnectMs = 1000;
// The other window can be busy opening a session.
constexpr int kAnswerMs = 5000;
constexpr qsizetype kMaxMessage = 64 * 1024;

// The message once all three NULs are in, false before that.
bool complete(const QByteArray& in, QList<QByteArray>& parts) {
    if (in.count('\0') < 3) return false;
    parts = in.split('\0');
    return true;
}

}  // namespace

QString instance_socket_path(const QString& engine_socket) {
    if (engine_socket.isEmpty()) return QString();
    return QFileInfo(engine_socket).absolutePath() + QStringLiteral("/ui.sock");
}

InstanceServer::InstanceServer(OnRequest on_request, QObject* parent)
    : QObject(parent), on_request_(std::move(on_request)) {}

InstanceServer::~InstanceServer() = default;

bool InstanceServer::listen(const QString& path) {
    if (path.isEmpty()) return false;
    {
        QLocalSocket other;
        other.connectToServer(path);
        if (other.waitForConnected(200)) return false;
    }
    QLocalServer::removeServer(path);
    server_ = std::make_unique<QLocalServer>();
    server_->setSocketOptions(QLocalServer::UserAccessOption);
    connect(server_.get(), &QLocalServer::newConnection, this, &InstanceServer::accept);
    if (server_->listen(path)) return true;
    server_.reset();
    return false;
}

void InstanceServer::accept() {
    while (QLocalSocket* socket = server_->nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        const auto read = [this, socket, in = QByteArray(), done = false]() mutable {
            if (done) return;
            in += socket->readAll();
            QList<QByteArray> parts;
            const bool whole = complete(in, parts);
            if (!whole && in.size() <= kMaxMessage) return;
            done = true;
            if (!whole || parts[0] != kMagic) {
                socket->abort();
                return;
            }
            socket->write(kTaken);
            socket->disconnectFromServer();
            // Later: opening is slow, and the answer has to leave first.
            const HandOver what{QString::fromUtf8(parts[2]), parts[1]};
            QTimer::singleShot(0, this, [this, what]() { on_request_(what); });
        };
        connect(socket, &QLocalSocket::readyRead, socket, read);
        // What came before the connection was picked up raises no signal.
        if (socket->bytesAvailable() > 0) {
            QTimer::singleShot(0, socket, [socket]() { emit socket->readyRead(); });
        }
    }
}

bool send_hand_over(const QString& path, const HandOver& what) {
    if (path.isEmpty()) return false;
    QLocalSocket socket;
    socket.connectToServer(path);
    if (!socket.waitForConnected(kConnectMs)) return false;
    QByteArray out(kMagic);
    out.append('\0').append(what.token).append('\0').append(what.file.toUtf8()).append('\0');
    socket.write(out);
    QElapsedTimer waited;
    waited.start();
    QByteArray answer;
    while (answer != kTaken) {
        const qint64 left = kAnswerMs - waited.elapsed();
        if (left <= 0) return false;
        // False too when the other side closed: what it wrote is read first.
        const bool more = socket.waitForReadyRead(static_cast<int>(left));
        answer += socket.readAll();
        if (!more && answer != kTaken) return false;
    }
    return true;
}

int hand_over_main(int argc, char** argv) {
    bool asked = false;
    QString file, engine_socket;
    for (int i = 1; i < argc; ++i) {
        const bool has_value = i + 1 < argc;
        if (std::strcmp(argv[i], "--hand-over") == 0) {
            if (!has_value) return 2;
            asked = true;
            file = QString::fromLocal8Bit(argv[++i]);
        } else if (std::strcmp(argv[i], "--engine-socket") == 0 && has_value) {
            engine_socket = QString::fromLocal8Bit(argv[++i]);
        }
    }
    if (!asked) return -1;
    const QCoreApplication app(argc, argv);
    QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN");
    if (token.isEmpty()) token = qgetenv("DESKTOP_STARTUP_ID");
    if (!file.isEmpty()) file = QFileInfo(file).absoluteFilePath();
    return send_hand_over(instance_socket_path(engine_socket), {file, token}) ? 0 : 1;
}

}  // namespace sonora::ui
