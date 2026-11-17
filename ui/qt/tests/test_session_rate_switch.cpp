// SPDX-License-Identifier: GPL-3.0-or-later
//
// A session at another sample rate (ADR-0270), on FakeEngine wired as
// main() wires it: Open of a 44.1 kHz session on a 48 kHz system asks the
// engine to switch and opens the session once the engine's document is at
// 44.1 kHz; New at a chosen rate does the same; an engine that refuses the
// switch leaves a held reason and no open waiting; an engine without the
// switch refuses the Open with both rates named, as before.
#include <QDir>
#include <QFile>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "replica_document.h"
#include "session_model.h"
#include "session_rate_switch.h"
#include "shell_model.h"
#include "sonora/api/engine_rate.h"
#include "sonora/api/fake_engine.h"
#include "sonora/model/session_file.h"
#include "timeline_document.h"

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;
using namespace sonora::ui;

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

struct Rig {
    QTemporaryDir sessions;
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(2, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    std::vector<QString> held;
    int base_notices = 0;  // the key map's own, standing in the footer already
    // The socket's greeting count, as main() probes it: a new value is a new
    // connection, seen by the adapter after the poll's model updates.
    uint64_t greetings = 1;

    static api::testing::FakeEngine::Config config(const QTemporaryDir& root, bool can_switch) {
        api::testing::FakeEngine::Config c;
        c.tracks = 2;
        c.sessions_root = root.path().toStdString();
        if (can_switch) c.capabilities.push_back(api::kCapabilityEngineRate);
        return c;
    }

    explicit Rig(bool can_switch) : fake(config(sessions, can_switch)) {
        session.setSessionsDir(sessions.path());
        engine.setFolderSink([this](const std::string& folder, bool untitled) {
            session.setEngineFolder(QString::fromStdString(folder), untitled);
        });
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_load_abandoned = [this](const std::string& refused, bool later_load) {
            if (refused.empty()) {
                session.openWasLost();
            } else {
                session.openWasRefused(QString::fromStdString(refused), later_load);
            }
        };
        // As main() wires a socket engine.
        engine.watchConnection([this]() { return greetings; }, [this](bool up) {
            if (doc.set_link(up)) session.documentUpdated();
        });
        QObject::connect(&session, &SessionModel::openNotice,
                         [this](const QString& text) {
                             if (!text.isEmpty()) held.push_back(text);
                             shell.setOpenNotice(text);
                         });
        session.installCommands(router.local());
        router.prepare({});
        link_rate_switch(shell, session);
        std::string error;
        CHECK(engine.connect(error));
        settle();
        CHECK(doc.synced());
        base_notices = static_cast<int>(shell.notices().size());
    }
    void settle() {
        for (int i = 0; i < 8; ++i) {
            shell.tick();
            QCoreApplication::processEvents();
        }
    }
    // A saved session at `rate` in the sessions folder, as another machine made it.
    QString saved_at(const char* name, uint32_t rate) {
        model::Snapshot s = make_empty_session(2, rate);
        s.settings.name = name;
        s.settings.session_id = model::new_session_id();
        std::string bytes, error;
        CHECK(model::serialize(s, model::WriteInfo{}, bytes, error));
        const QString dir = QDir(sessions.path()).filePath(QString::fromLatin1(name));
        QDir().mkpath(QDir(dir).filePath(QStringLiteral("Audio Files")));
        const QString file = QDir(dir).filePath(QString::fromLatin1(name) + QStringLiteral(".sonora"));
        QFile f(file);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(bytes.data(), static_cast<qint64>(bytes.size()));
        return file;
    }
};

void open_switches_then_opens() {
    Rig r(true);
    CHECK(r.shell.engineRuns(api::kCommandSwitchRate));
    const QString file = r.saved_at("Slow", 44100);
    std::string why;
    CHECK(r.session.openSessionFile(file, false, why));
    CHECK(r.session.rateSwitchPending() == 44100);
    r.settle();
    CHECK(r.fake.rate_switches() == 1);
    CHECK(r.session.rateSwitchPending() == 0);
    CHECK(r.fake.document().settings.sample_rate == 44100);
    CHECK(r.fake.document().settings.name == "Slow");
    CHECK(r.doc.snapshot().settings.name == "Slow");
    CHECK(r.held.empty() && r.shell.notices().size() == r.base_notices);
}

// The owner's host (2026-11-16): the restarted engine's Snapshot at the new
// rate and its new connection are seen in one poll, the Snapshot first. The
// Open must survive the link change that drops unanswered model requests.
void open_survives_the_reconnect() {
    Rig r(true);
    const QString file = r.saved_at("Slow", 44100);
    std::string why;
    CHECK(r.session.openSessionFile(file, false, why));
    ++r.greetings;  // the restart: a new Hello, after the fresh document
    r.settle();
    CHECK(r.fake.rate_switches() == 1 && r.session.rateSwitchPending() == 0);
    CHECK(r.fake.document().settings.name == "Slow");
    CHECK(r.doc.snapshot().settings.name == "Slow");
    CHECK(r.doc.snapshot().settings.sample_rate == 44100);
    CHECK(r.held.empty());
}

void new_at_a_chosen_rate() {
    Rig r(true);
    const QVariantMap choices = r.session.newSessionChoices();
    CHECK(choices[QStringLiteral("rate")].toInt() == 48000);
    for (const QVariant& v : choices[QStringLiteral("rates")].toList()) {
        CHECK(v.toMap()[QStringLiteral("on")].toBool());
    }
    CHECK(r.session.newSession(QStringLiteral("Fast"), false, 96000).isEmpty());
    CHECK(r.session.rateSwitchPending() == 96000);
    r.settle();
    CHECK(r.fake.rate_switches() == 1 && r.session.rateSwitchPending() == 0);
    CHECK(r.doc.snapshot().settings.sample_rate == 96000);
    CHECK(r.doc.snapshot().settings.name == "Fast");
}

void a_refused_switch_is_held() {
    Rig r(true);
    // A take the interface has not seen yet: the engine refuses.
    CommandContext arm;
    arm.target = 0;
    r.engine.send("track.toggle_arm", arm);
    r.engine.send("transport.record", CommandContext{});
    r.settle();
    const QString file = r.saved_at("Slow", 44100);
    std::string why;
    CHECK(r.session.openSessionFile(file, false, why));
    r.settle();
    CHECK(r.fake.rate_switches() == 0 && r.session.rateSwitchPending() == 0);
    CHECK(r.held.size() == 1 && r.held[0].contains(QStringLiteral("take is recording")) &&
          r.held[0].contains(QStringLiteral("Slow.sonora")));
    CHECK(r.doc.snapshot().settings.sample_rate == 48000);
    // Held in the footer until put away: and the next open that works drops it.
    CHECK(r.shell.notices().size() == r.base_notices + 1);
    r.shell.dismissNotice(r.base_notices);
    CHECK(r.shell.notices().size() == r.base_notices);
    r.shell.setOpenNotice(QStringLiteral("stale"));
    r.session.openNotice(QString());
    CHECK(r.shell.notices().size() == r.base_notices);
}

void no_switch_refuses_as_before() {
    Rig r(false);
    CHECK(!r.shell.engineRuns(api::kCommandSwitchRate));
    CHECK(r.session.newSessionChoices()[QStringLiteral("rates")].toList().size() == 4);
    const QString file = r.saved_at("Slow", 44100);
    std::string why;
    CHECK(!r.session.openSessionFile(file, false, why));
    CHECK(mentions(why, "44100") && mentions(why, "48000") && mentions(why, "cannot change"));
    CHECK(r.session.rateSwitchPending() == 0 && r.fake.rate_switches() == 0);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    open_switches_then_opens();
    open_survives_the_reconnect();
    new_at_a_chosen_rate();
    a_refused_switch_is_held();
    no_switch_refuses_as_before();
    if (failures == 0) std::printf("ui_session_rate_switch: all passed\n");
    return failures == 0 ? 0 : 1;
}
