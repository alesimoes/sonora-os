// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kiosk never runs on the fake engine (engine_wait.h): with no engine
// listening it shows the wait and attaches when the engine comes; --demo
// and --fake-engine still run on the fake, and a desktop start with no
// engine keeps its fake. Where the engine binary is built, the wait is run
// against sonora-engine itself, started after the interface.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>

#include "engine_wait.h"
#include "register_types.h"
#include "sonora/client/socket_engine.h"
#include "sonora/platform/ipc.h"
#include "sonora/platform/process.h"

#ifdef SONORA_ENGINE_BIN
#include <unistd.h>
#endif

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

EngineChoice choose(bool fake_engine, bool demo, bool kiosk, bool live,
                  bool demo_on_engine = false) {
    EngineChoiceInput in;
    in.fake_engine = fake_engine;
    in.demo = demo;
    in.kiosk = kiosk;
    in.demo_on_engine = demo_on_engine;
    in.endpoint_live = live;
    return choose_engine(in);
}

void the_choice() {
    // The kiosk waits, engine or not (with one it attaches at the first step).
    CHECK(choose(false, false, true, false) == EngineChoice::WaitForSocket);
    CHECK(choose(false, false, true, true) == EngineChoice::WaitForSocket);
    // --demo with no engine is the fake, on the kiosk as on a desktop.
    CHECK(choose(false, true, false, false) == EngineChoice::Fake);
    CHECK(choose(false, true, true, false) == EngineChoice::Fake);
    // --demo never reaches a live engine: its Load would replace the session
    // open there. Only --demo-on-engine, by name, does.
    CHECK(choose(false, true, false, true) == EngineChoice::Fake);
    CHECK(choose(false, true, true, true) == EngineChoice::Fake);
    CHECK(choose(false, true, false, true, true) == EngineChoice::Socket);
    CHECK(choose(true, true, false, true, true) == EngineChoice::Fake);
    // --fake-engine wins over everything.
    CHECK(choose(true, false, true, true) == EngineChoice::Fake);
    CHECK(choose(true, false, false, true) == EngineChoice::Fake);
    // A desktop start keeps its fallback, said on screen by main().
    CHECK(choose(false, false, false, false) == EngineChoice::Fake);
    CHECK(choose(false, false, false, true) == EngineChoice::Socket);
}

void the_steps() {
    bool live = false;
    EngineWaiter::Attach answer = EngineWaiter::Attach::NotYet;
    int attaches = 0;
    EngineWaiter w(
        QStringLiteral("/run/sonora/engine.sock"), [&live]() { return live; },
        [&](std::string& why) {
            ++attaches;
            why = answer == EngineWaiter::Attach::Refused ? "protocol 70, not 78" : "no hello yet";
            return answer;
        });
    CHECK(w.step() == EngineWaiter::Step::Waiting);
    CHECK(w.detail().contains(QStringLiteral("No engine is listening at /run/sonora/engine.sock")));
    CHECK(attaches == 0);   // nothing listening: no connection is tried

    live = true;
    CHECK(w.step() == EngineWaiter::Step::Waiting);
    CHECK(attaches == 1 && w.detail().contains(QStringLiteral("no hello yet")));

    answer = EngineWaiter::Attach::Attached;
    CHECK(w.step() == EngineWaiter::Step::Attached);
    CHECK(w.attempts() == 3);

    answer = EngineWaiter::Attach::Refused;
    CHECK(w.step() == EngineWaiter::Step::Refused);
    CHECK(w.refusal().contains(QStringLiteral("protocol 70")));

    // No endpoint at all (no IPC on this system): waits and says why.
    EngineWaiter none(QString(), []() { return true; }, [](std::string&) {
        return EngineWaiter::Attach::Attached;
    });
    CHECK(none.step() == EngineWaiter::Step::Waiting);
    CHECK(none.detail().contains(QStringLiteral("no engine control socket")));
}

void the_run() {
    // An engine already up: no page.
    int shown = 0;
    EngineWaiter up(QStringLiteral("e"), []() { return true; },
                    [](std::string&) { return EngineWaiter::Attach::Attached; });
    CHECK(up.run(1, [&shown]() { ++shown; }) == EngineWaiter::Step::Attached);
    CHECK(shown == 0);

    // One that comes after a few looks: the page once, then attached.
    int looks = 0;
    EngineWaiter later(QStringLiteral("e"), [&looks]() { return ++looks > 3; },
                       [](std::string&) { return EngineWaiter::Attach::Attached; });
    CHECK(later.run(1, [&shown]() { ++shown; }) == EngineWaiter::Step::Attached);
    CHECK(shown == 1 && looks == 4);

    // The page closed: the wait ends, unattached.
    EngineWaiter closed(QStringLiteral("e"), []() { return false; },
                        [](std::string&) { return EngineWaiter::Attach::Attached; });
    CHECK(closed.run(1, [&closed]() { closed.stop(); }) == EngineWaiter::Step::Waiting);

    // With a grace, an engine that answers inside it never shows the page.
    int asked = 0;
    int paged = 0;
    EngineWaiter soon(QStringLiteral("/x"), []() { return true; }, [&asked](std::string&) {
        return ++asked < 3 ? EngineWaiter::Attach::NotYet : EngineWaiter::Attach::Attached;
    });
    CHECK(soon.run(1, [&paged]() { ++paged; }, 10) == EngineWaiter::Step::Attached);
    CHECK(paged == 0);
}

// While a connection waits for its Hello no probe is made; once it is lost
// the probe decides again.
void one_connection_at_a_time() {
    int probes = 0;
    EngineWaiter::Attach answer = EngineWaiter::Attach::NotYet;
    EngineWaiter w(QStringLiteral("e"), [&probes]() { return ++probes > 0; },
                   [&answer](std::string&) { return answer; });
    CHECK(w.step() == EngineWaiter::Step::Waiting && probes == 1);
    CHECK(w.step() == EngineWaiter::Step::Waiting && probes == 1);
    answer = EngineWaiter::Attach::Away;
    CHECK(w.step() == EngineWaiter::Step::Waiting && probes == 1);
    CHECK(w.step() == EngineWaiter::Step::Waiting && probes == 2);
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void the_page() {
    EngineWaiter w(QStringLiteral("/run/sonora/engine.sock"), []() { return false; },
                   [](std::string&) { return EngineWaiter::Attach::NotYet; });
    w.step();
    QQuickView view;
    QString error;
    CHECK(load_engine_wait_page(view, w, error));
    if (!error.isEmpty()) std::fprintf(stderr, "%s\n", qPrintable(error));
    QQuickItem* root = view.rootObject();
    CHECK(root != nullptr);
    if (root == nullptr) return;
    QQuickItem* title = named(root, QStringLiteral("engineWaitTitle"));
    QQuickItem* detail = named(root, QStringLiteral("engineWaitDetail"));
    CHECK(title != nullptr && title->property("text").toString().contains(QStringLiteral("waiting")));
    CHECK(detail != nullptr &&
          detail->property("text").toString().contains(QStringLiteral("No engine is listening")));
}

#ifdef SONORA_ENGINE_BIN
namespace fs = std::filesystem;

// An engine that listens and is still starting: every step waits on the one
// connection the first step made.
void a_slow_hello_keeps_its_connection() {
    const fs::path dir = fs::temp_directory_path() /
                         ("sonora_test_slow_hello_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(dir, ec);
    const std::string endpoint = (dir / "sock" / "engine.sock").string();
    fs::create_directories(dir, ec);
    std::string error;
    auto listener = platform::ControlListener::listen(endpoint, error);
    CHECK(listener != nullptr);
    if (!listener) return;
    std::unique_ptr<client::SocketEngine> attached;
    EngineWaiter w(QString::fromStdString(endpoint), []() { return true; },
                   socket_attacher(endpoint, 20, attached));
    for (int i = 0; i < 3; ++i) CHECK(w.step() == EngineWaiter::Step::Waiting);
    CHECK(w.detail().contains(QStringLiteral("is starting")) && !attached);
    const auto first = listener->accept(1000, error);
    CHECK(first != nullptr);
    CHECK(listener->accept(0, error) == nullptr);
    listener.reset();
    fs::remove_all(dir, ec);
}

// The kiosk started before the engine: it waits, then attaches to the
// engine started after it, through the same attacher main() uses.
void attaches_to_a_late_engine() {
    const fs::path dir = fs::temp_directory_path() /
                         ("sonora_test_engine_wait_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    const std::string endpoint = (dir / "sock" / "engine.sock").string();

    std::unique_ptr<client::SocketEngine> attached;
    EngineWaiter w(QString::fromStdString(endpoint),
                   [&endpoint]() { return platform::endpoint_live(endpoint); },
                   socket_attacher(endpoint, 5000, attached));
    CHECK(w.step() == EngineWaiter::Step::Waiting);
    CHECK(w.detail().contains(QStringLiteral("No engine is listening")));
    CHECK(!attached);

    platform::ChildProcess::Options o;
    o.stdout_path = (dir / "engine.out").string();
    o.stderr_path = (dir / "engine.err").string();
    std::string error;
    auto engine = platform::ChildProcess::spawn(
        {SONORA_ENGINE_BIN, "--backend", "fake", "--tracks", "2", "--dir",
         (dir / "session").string(), "--control-socket", endpoint, "--headless", "--no-memlock",
         "--latency-file", (dir / "latency.conf").string(), "--settings-file",
         (dir / "engine_settings.json").string()},
        o, error);
    CHECK(engine != nullptr);
    if (!engine) return;

    // Bounded by steps, each of which either finds nothing listening or
    // waits for the engine's Hello.
    EngineWaiter::Step s = EngineWaiter::Step::Waiting;
    for (int i = 0; i < 3000 && s == EngineWaiter::Step::Waiting; ++i) {
        s = w.step();
        if (s == EngineWaiter::Step::Waiting) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(s == EngineWaiter::Step::Attached);
    CHECK(attached && attached->connected());

    attached.reset();
    engine->terminate();
    if (!engine->wait(10000)) engine->kill();
    engine->wait(-1);
    fs::remove_all(dir, ec);
}
#endif

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_choice();
    the_steps();
    the_run();
    one_connection_at_a_time();
    the_page();
#ifdef SONORA_ENGINE_BIN
    a_slow_hello_keeps_its_connection();
    attaches_to_a_late_engine();
#endif
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ui_engine_wait: all passed\n");
    return 0;
}
