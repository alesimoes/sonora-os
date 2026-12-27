// SPDX-License-Identifier: GPL-3.0-or-later
//
// A second launch hands its session to the window that is open: the path and
// the activation token cross the socket, a socket nobody answers is refused
// or replaced, and the session opens only over nothing unsaved.
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "instance_host.h"
#include "instance_link.h"
#include "open_dashboard_fixture.h"
#include "peak_source.h"
#include "session_model.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

// Runs the blocking side on a thread while this one serves.
bool while_serving(const std::function<bool()>& client) {
    QEventLoop loop;
    bool answer = false;
    std::thread other([&]() {
        answer = client();
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    other.join();
    // The request is delivered after the answer has left.
    QCoreApplication::processEvents();
    return answer;
}

int the_path_and_the_token_cross() {
    QTemporaryDir dir;
    const QString path = instance_socket_path(dir.filePath(QStringLiteral("engine.sock")));
    CHECK(path == dir.filePath(QStringLiteral("ui.sock")));
    CHECK(instance_socket_path(QString()).isEmpty());
    const HandOver sent{QStringLiteral("/s/M\u00fasica 1/M\u00fasica 1.sonora"), "token-7"};
    CHECK(!send_hand_over(path, sent));  // nobody there

    std::vector<HandOver> got;
    InstanceServer server([&got](const HandOver& w) { got.push_back(w); });
    CHECK(server.listen(path));
    CHECK(while_serving([&]() { return send_hand_over(path, sent); }));
    CHECK(got.size() == 1 && got[0].file == sent.file && got[0].token == sent.token);
    // No path: only the window is wanted.
    CHECK(while_serving([&]() { return send_hand_over(path, {}); }));
    CHECK(got.size() == 2 && got[1].file.isEmpty());

    // What is not the message is dropped unanswered.
    CHECK(while_serving([&]() {
        QLocalSocket s;
        s.connectToServer(path);
        if (!s.waitForConnected(5000)) return false;
        s.write(QByteArray("GET / HTTP/1.1\0\0\0", 17));
        s.waitForDisconnected(5000);
        return s.readAll().isEmpty();
    }));
    CHECK(got.size() == 2);

    // A second window does not take the first one's place.
    CHECK(while_serving([&]() {
        InstanceServer second([](const HandOver&) {});
        return !second.listen(path);
    }));
    return 0;
}

int a_socket_left_behind_is_replaced() {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("ui.sock"));
    QFile left(path);
    CHECK(left.open(QIODevice::WriteOnly));
    left.close();
    InstanceServer server([](const HandOver&) {});
    CHECK(server.listen(path));
    return 0;
}

int it_opens_only_over_nothing_unsaved() {
    QTemporaryDir dir;
    const QString a = ui::testing::save_listed_session(dir.path(), "A", 48000, 3, false);
    const QString b = ui::testing::save_listed_session(dir.path(), "B", 48000, 4, false);
    CHECK(!a.isEmpty() && !b.isEmpty());
    ModelDocument doc(make_empty_session(1, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel session(doc, peaks, true);
    session.setSessionsDir(dir.path());
    QString asked, held;
    const auto ask = [&asked](const QString& f) { asked = f; };
    QObject::connect(&session, &SessionModel::openNotice, [&held](const QString& t) { held = t; });

    CHECK(!open_handed_over(session, QString(), ask) && asked.isEmpty() && held.isEmpty());
    CHECK(open_handed_over(session, a, ask) && session.sessionFile() == a && asked.isEmpty());
    // Its folder means the same session; it is open already.
    CHECK(open_handed_over(session, QFileInfo(a).absolutePath(), ask));

    std::string why;
    CHECK(session.controller().set_gain(0, -3.0f, why) && session.dirty());
    CHECK(!open_handed_over(session, b, ask));
    CHECK(asked == b && session.sessionFile() == a && session.dirty());

    // A fader move is no undo step (ADR-0008 section 4.2): it is discarded.
    CHECK(session.openSession(a, true) && !session.dirty());
    CHECK(!open_handed_over(session, dir.filePath(QStringLiteral("gone.sonora")), ask));
    CHECK(held.contains(QStringLiteral("gone.sonora was not opened")) && session.sessionFile() == a);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (the_path_and_the_token_cross() != 0) return 1;
    if (a_socket_left_behind_is_replaced() != 0) return 1;
    if (it_opens_only_over_nothing_unsaved() != 0) return 1;
    std::printf("instance link: ok\n");
    return 0;
}
