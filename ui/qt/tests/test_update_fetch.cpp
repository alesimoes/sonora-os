// SPDX-License-Identifier: GPL-3.0-or-later
//
// The update check's network edge (ADR-0344 section 4) against a loopback
// server that records the raw request: exactly a bare GET of the fixed
// path, the fixed User-Agent and Accept-Language, and nothing else that
// could tell one install from another (no cookie, body, query, version or
// conditional header). Also: http off loopback refused before any
// connection, the size cap, an HTTP error, a package written and capped.
// No real network; waits run the event loop until the reply's own completion
// callback fires, and fail only when nothing moves any more (progress-bound).
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <cstdio>
#include <map>
#include <string>

#include "sonora/update/manifest.h"
#include "update_fetch_qt.h"

using namespace sonora;
using namespace sonora::ui;
using update::FetchRequest;
using update::FetchResult;
using update::FetchStatus;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

// Bumped by every sign of life on either side (a connection, bytes read by
// the server, a download progress report); the wait fails only when it stops.
int progress_ticks = 0;

// Answers every connection with `reply` once the request's headers are in,
// and keeps what came.
class CaptureServer {
public:
    explicit CaptureServer(QByteArray reply) : reply_(std::move(reply)) {
        server_.listen(QHostAddress::LocalHost, 0);
        QObject::connect(&server_, &QTcpServer::newConnection, &server_, [this] {
            QTcpSocket* s = server_.nextPendingConnection();
            ++connections;
            ++progress_ticks;
            QObject::connect(s, &QTcpSocket::readyRead, s, [this, s] {
                request += s->readAll();
                ++progress_ticks;
                if (request.contains("\r\n\r\n") && !answered_) {
                    answered_ = true;
                    s->write(reply_);
                    s->disconnectFromHost();
                }
            });
        });
    }
    std::string base() const {
        return "http://127.0.0.1:" + std::to_string(server_.serverPort()) + "/sonora";
    }
    QByteArray request;
    int connections = 0;

private:
    QTcpServer server_;
    QByteArray reply_;
    bool answered_ = false;
};

QByteArray ok_reply(const QByteArray& body) {
    return "HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) +
           "\r\nConnection: close\r\n\r\n" + body;
}

// Runs the event loop until `done()` holds. Not a count of loop turns:
// processEvents(WaitForMoreEvents, ms) does not block for the event, so a
// count of turns measured nothing and ran out in microseconds under load.
// Fails after kIdleWindowMs with no progress at all, however long the whole
// exchange took.
template <typename Done>
bool wait_for(Done done) {
    constexpr int kIdleWindowMs = 5000;
    QEventLoop loop;
    QTimer poll;
    int last_seen = progress_ticks;
    int idle_ms = 0;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (done()) {
            loop.quit();
            return;
        }
        idle_ms = progress_ticks != last_seen ? 0 : idle_ms + 20;
        last_seen = progress_ticks;
        if (idle_ms >= kIdleWindowMs) loop.quit();
    });
    poll.start(20);
    if (!done()) loop.exec();
    return done();
}

FetchResult get(QtManifestSource& source, const std::string& url, std::size_t cap) {
    FetchResult out;
    bool done = false;
    FetchRequest q;
    q.url = url;
    q.max_bytes = cap;
    q.timeout_ms = 10000;
    source.get(q, [&](FetchResult r) {
        out = std::move(r);
        done = true;
    });
    CHECK(wait_for([&] { return done; }));
    return out;
}

void exact_request() {
    const QByteArray body = "{\"schema\":1}";
    CaptureServer server(ok_reply(body));
    QNetworkAccessManager nam;
    QtManifestSource source(nam, UpdateSchemes::LoopbackHttpForTests);
    const FetchResult r = get(source, update::manifest_url(server.base(), "stable"), update::kMaxManifestBytes);
    CHECK(r.status == FetchStatus::Ok && r.bytes == body.toStdString());
    CHECK(server.connections == 1);

    const int end = server.request.indexOf("\r\n\r\n");
    CHECK(end > 0 && end + 4 == server.request.size());   // no body
    const QList<QByteArray> lines = server.request.left(end).split('\n');
    CHECK(!lines.isEmpty() && lines[0].trimmed() == "GET /sonora/stable/manifest.json HTTP/1.1");
    std::map<std::string, std::string> headers;
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const int colon = line.indexOf(':');
        CHECK(colon > 0);
        headers[line.left(colon).toLower().toStdString()] = line.mid(colon + 1).trimmed().toStdString();
    }
    CHECK(headers["user-agent"] == update::kUserAgent);
    CHECK(headers["accept-language"] == kUpdateAcceptLanguage);
    // Cache-Control and Pragma come from CacheLoadControl AlwaysNetwork,
    // which Qt writes unconditionally and the fetch needs (without it the
    // replies stopped completing, 5a7ceac02). They are allowed only as the
    // fixed "no-cache": a constant carries nothing about the operator.
    for (const auto& h : headers) {
        const bool no_cache = (h.first == "cache-control" || h.first == "pragma") && h.second == "no-cache";
        const bool allowed = h.first == "host" || h.first == "user-agent" || h.first == "accept-language" ||
                             h.first == "accept-encoding" || h.first == "connection" || no_cache;
        if (!allowed) std::fprintf(stderr, "unexpected header: %s\n", h.first.c_str());
        CHECK(allowed);
    }
}

void http_refused_off_loopback() {
    QNetworkAccessManager nam;
    QtManifestSource strict(nam);
    CaptureServer server(ok_reply("x"));
    CHECK(get(strict, server.base() + "/stable/manifest.json", 100).status == FetchStatus::InsecureUrl);
    CHECK(server.connections == 0);
    QtManifestSource loose(nam, UpdateSchemes::LoopbackHttpForTests);
    CHECK(get(loose, "http://u.example/stable/manifest.json", 100).status == FetchStatus::InsecureUrl);
    CHECK(get(loose, server.base() + "/stable/manifest.json?v=1", 100).status == FetchStatus::InsecureUrl);
    CHECK(server.connections == 0);
}

void caps_and_errors() {
    {
        CaptureServer server(ok_reply(QByteArray(2000, 'x')));
        QNetworkAccessManager nam;
        QtManifestSource source(nam, UpdateSchemes::LoopbackHttpForTests);
        const FetchResult r = get(source, server.base() + "/stable/manifest.json", 1000);
        CHECK(r.status == FetchStatus::TooLarge && r.bytes.empty());
    }
    {
        CaptureServer server("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        QNetworkAccessManager nam;
        QtManifestSource source(nam, UpdateSchemes::LoopbackHttpForTests);
        CHECK(get(source, server.base() + "/stable/manifest.json", 1000).status == FetchStatus::HttpError);
    }
}

void package() {
    QTemporaryDir dir;
    const std::string path = (dir.path() + QStringLiteral("/p.deb")).toStdString();
    const QByteArray body(5000, 'p');
    for (const std::size_t cap : {std::size_t{5000}, std::size_t{4000}}) {
        CaptureServer server(ok_reply(body));
        QNetworkAccessManager nam;
        QtPackageFetcher fetcher(nam, UpdateSchemes::LoopbackHttpForTests);
        FetchRequest q;
        q.url = server.base() + "/p.deb";
        q.max_bytes = cap;
        q.timeout_ms = 10000;
        FetchResult out;
        bool done = false;
        fetcher.fetch(q, path, [](uint64_t, uint64_t) { ++progress_ticks; }, [&](FetchResult r) {
            out = std::move(r);
            done = true;
        });
        CHECK(wait_for([&] { return done; }));
        if (cap == 5000) {
            CHECK(out.status == FetchStatus::Ok && QFile(QString::fromStdString(path)).size() == 5000);
        } else {
            CHECK(out.status == FetchStatus::TooLarge && !QFile::exists(QString::fromStdString(path)));
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    exact_request();
    http_refused_off_loopback();
    caps_and_errors();
    package();
    if (failures == 0) std::printf("ui_update_fetch: all passed\n");
    return failures == 0 ? 0 : 1;
}
