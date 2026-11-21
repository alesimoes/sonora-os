// SPDX-License-Identifier: GPL-3.0-or-later
// The transport built without OpenSSL (ADR-0307 §6): it answers NoTls before
// any socket exists, so a listening server sees no connection at all, and
// the core turns that into "this build has no TLS", never clear text.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../src/net/socket_transport.h"
#include "assistant_core.h"
#include "sonora/assistant/key_store.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

using namespace sonora;
using namespace sonora::assistant;

namespace {

struct NoNative final : model::PlanSource {
    bool propose(const model::Snapshot&, model::Plan&, std::string& error) override {
        error = "none";
        return false;
    }
};

int listener(int& port) {
    int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
    socklen_t l = sizeof a;
    ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
    port = ntohs(a.sin_port);
    ::listen(fd, 4);
    return fd;
}

}  // namespace

int main() {
    CHECK(!tls_available());
    int port = 0;
    int fd = listener(port);
    std::string logs;
    const std::string key = "sk-test-SECRET-1234567890";
    for (const std::string& url : {"https://127.0.0.1:" + std::to_string(port) + "/",
                                   "http://127.0.0.1:" + std::to_string(port) + "/"}) {
        TransportConfig c;
        c.url = url;
        c.log = [&logs](const std::string& m) { logs += m + "\n"; };
        SocketTransport t(c);
        Response r;
        CHECK(t.post(Request{"{}"}, key, r) == TransportStatus::NoTls);
        CHECK(r.status == TransportStatus::NoTls && r.http_status == 0);
    }
    // post() opened no socket, so nothing is pending on the listener.
    CHECK(::accept(fd, nullptr, nullptr) < 0);
    ::close(fd);
    CHECK(logs.find("no TLS") != std::string::npos);
    CHECK(logs.find(key) == std::string::npos);

    AssistantSettings settings;
    settings.enabled = true;
    MemoryKeyStore keys;
    std::string err;
    CHECK(keys.save(key, err));
    SocketTransport t(TransportConfig{});
    NoNative native;
    AssistantCore core(settings, keys, t, native);
    Suggestion s = core.suggest(FeatureBundle{}, model::Snapshot{});
    CHECK(s.why == Unavailable::NoTls && s.source == Source::Native);
    CHECK(std::strstr(unavailable_text(s.why), "this build has no TLS") != nullptr);
    std::puts("assistant net without TLS: ok");
    return 0;
}
