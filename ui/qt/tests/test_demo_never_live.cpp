// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-ui --demo must never write to a live engine (2026-11-20: a second
// `sonora-ui --demo` loaded the demo session over the owner's open one, and
// the engine broadcast it to every client). A real sonora-engine, run as a
// process, is the live one; an observer client watches its session while
// sonora-ui --demo is pointed at its socket, and the session must not change.
// --demo-on-engine without a socket refuses to start. Runs in a private
// runtime dir.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "control_adapter.h"
#include "replica_document.h"
#include "sonora/client/socket_engine.h"
#include "sonora/model/operations.h"
#include "sonora/platform/process.h"
#include "timeline_document.h"

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

namespace fs = std::filesystem;
using namespace sonora;
using namespace sonora::ui;
using Clock = std::chrono::steady_clock;

// An interface that only watches the engine's document.
struct Observer {
    explicit Observer(const std::string& endpoint) : se(options(endpoint)) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) { doc.receive(u, r); });
    }
    static client::SocketEngine::Options options(const std::string& endpoint) {
        client::SocketEngine::Options o;
        o.endpoint = endpoint;
        o.connect_timeout_ms = 20000;
        return o;
    }
    template <typename Pred>
    bool settle(Pred pred, int ms = 20000) {
        const auto end = Clock::now() + std::chrono::milliseconds(ms);
        while (Clock::now() < end) {
            engine.poll(outcomes);
            if (pred()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return pred();
    }
    std::size_t tracks() const { return doc.snapshot().edit->tracks.size(); }
    std::size_t markers() const { return doc.snapshot().edit->markers->markers.size(); }

    client::SocketEngine se;
    ControlAdapter engine{se};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(4, 48000)};
    std::vector<CommandOutcome> outcomes;
};

int run_ui(const fs::path& dir, const std::vector<std::string>& args) {
    std::vector<std::string> argv{SONORA_UI_BIN};
    argv.insert(argv.end(), args.begin(), args.end());
    platform::ChildProcess::Options o;
    o.stdout_path = (dir / "ui.out").string();
    o.stderr_path = (dir / "ui.err").string();
    std::string error;
    auto p = platform::ChildProcess::spawn(argv, o, error);
    if (!p) {
        std::fprintf(stderr, "  spawn: %s\n", error.c_str());
        return -1;
    }
    if (!p->wait(120000)) {
        p->kill();
        p->wait(-1);
        return -2;
    }
    return p->exited_normally() ? p->exit_code() : -3;
}

void demo_leaves_the_live_session_alone(const fs::path& dir) {
    const std::string sock = (dir / "sock" / "engine.sock").string();
    platform::ChildProcess::Options eo;
    eo.stdout_path = (dir / "engine.out").string();
    eo.stderr_path = (dir / "engine.err").string();
    std::string error;
    auto engine = platform::ChildProcess::spawn(
        {SONORA_ENGINE_BIN, "--backend", "fake", "--tracks", "4", "--dir",
         (dir / "session").string(), "--control-socket", sock, "--headless", "--no-memlock"},
        eo, error);
    CHECK(engine != nullptr);
    if (!engine) return;

    {
        Observer o(sock);
        CHECK(o.engine.connect(error));
        CHECK(o.settle([&]() { return o.doc.synced(); }));
        const std::size_t before = o.tracks();
        CHECK(before == 4);

        const int rc = run_ui(dir, {"--demo", "--engine-socket", sock, "--screenshot",
                                    (dir / "shot.png").string(), "--after", "0.5"});
        CHECK(rc == 0);   // it ran to the end, on an engine of its own
        CHECK(fs::exists(dir / "shot.png"));

        // Whatever the demo sent was sent before it exited, and the engine
        // answers this edit after it: once it is back, the observer has seen
        // any broadcast the demo caused.
        model::AddMarker m;
        m.marker.id = o.doc.reserve_id();
        m.marker.position = 48000;
        m.marker.name = "after";
        std::string why;
        CHECK(o.doc.submit(m, why));
        CHECK(o.settle([&]() { return o.doc.in_flight() == 0 && o.markers() >= 1; }));
        CHECK(o.tracks() == before);   // the demo's tracks never arrived
        CHECK(o.markers() == 1);       // nor its markers
    }
    engine->terminate();
    if (!engine->wait(10000)) engine->kill();
    engine->wait(-1);
}

}  // namespace

int main() {
    char tmpl[] = "/tmp/sonora-demo-never-live.XXXXXX";
    if (::mkdtemp(tmpl) == nullptr) return 2;
    const fs::path dir = tmpl;
    ::setenv("QT_QPA_PLATFORM", "offscreen", 1);
    ::setenv("XDG_RUNTIME_DIR", tmpl, 1);   // never the real runtime dir
    ::setenv("HOME", tmpl, 1);

    demo_leaves_the_live_session_alone(dir);
    // Naming the engine to load onto is required: no default socket.
    CHECK(run_ui(dir, {"--demo-on-engine"}) != 0);
    CHECK(run_ui(dir, {"--scene", "no-such-scene"}) != 0);

    std::error_code ec;
    fs::remove_all(dir, ec);
    return failures == 0 ? 0 : 1;
}
