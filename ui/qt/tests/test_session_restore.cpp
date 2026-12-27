// SPDX-License-Identifier: GPL-3.0-or-later
//
// Opening Sonora brings back the last session as of its last autosave
// (ADR-0303, plan ui.autosave_restore), on FakeEngine wired as main() wires
// it: a fresh engine plus the remembered session opens with restore and the
// line; an engine that already holds a session is attached to, never
// replaced (the 2026-11-20 case); a missing file starts Untitled with a
// status line and no dialog; the preferences turn it off; Save clears the
// line; Revert to saved loads the file and sets the autosave aside; and no
// held notice (the Notifications panel) comes from a restore or an open.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "replica_document.h"
#include "session_files.h"
#include "session_model.h"
#include "session_restore.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"
#include "sonora/model/session_file.h"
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

constexpr uint64_t kAutosavedAt = 1'700'000'000'000ULL;

struct MemoryStore final : LastSessionStore {
    QString value;
    QString last() const override { return value; }
    void set_last(const QString& f) override { value = f; }
};

// One interface and its engine, as main() wires them.
struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(4, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    QTemporaryDir dir;
    MemoryStore store;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        return c;
    }

    explicit Rig(bool untitled = true) {
        session.setSessionsDir(dir.path());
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
        QObject::connect(&session, &SessionModel::openNotice, &shell, &ShellModel::setOpenNotice);
        session.installCommands(router.local());
        router.prepare({});
        session.setEngineFolder(dir.path() + QStringLiteral("/Untitled"), untitled);
    }

    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    bool ready() { return doc.synced() && !session.engineFolder().isEmpty(); }
};

// The session file's bytes as a Load carries them, of `tracks` tracks.
std::string session_bytes(uint32_t tracks) {
    model::WriteInfo info;
    info.written_by = "test";
    std::string session, error;
    std::vector<std::string> parts;
    const model::Snapshot s = make_empty_session(tracks, 48000);
    if (!model::encode_load_parts(s, info, session, parts, error, nullptr,
                                  api::wire::kMaxPartBytes)) {
        std::fprintf(stderr, "encode: %s\n", error.c_str());
        return {};
    }
    return session;
}

// A saved session of four tracks, written by `writer`'s engine; its file.
QString saved_session(Rig& writer) {
    std::string why;
    if (!writer.session.saveSession(why)) return {};
    writer.settle();
    return writer.session.sessionFile();
}

// The launch of a fresh interface on a fresh engine, with `file` remembered
// and an autosave of five tracks newer than it.
struct Launch {
    Rig writer;
    QString file;
    Rig r;
    SessionLaunch launch;

    Launch()
        : writer(),
          file((writer.connect(), saved_session(writer))),
          r(),
          launch(r.session, r.store, [this] { return r.ready(); }) {
        r.store.value = file;
        r.fake.set_autosave(file.toStdString(), session_bytes(5), kAutosavedAt);
        r.connect();
    }
};

int a_fresh_engine_restores_the_newer_autosave() {
    Launch l;
    CHECK(!l.file.isEmpty());
    QSignalSpy held(&l.r.session, &SessionModel::openNotice);
    QSignalSpy said(&l.r.session, &SessionModel::notice);
    CHECK(l.r.doc.snapshot().edit->tracks.size() == 4);
    CHECK(l.launch.attempt() == LaunchOutcome::Opened);
    l.r.settle();
    // The autosave's session is what is shown, and the file stays the session's.
    CHECK(l.r.doc.snapshot().edit->tracks.size() == 5);
    CHECK(l.r.session.sessionFile() == l.file);
    CHECK(l.r.fake.saved_file() == l.file.toStdString());
    CHECK(l.r.session.restoredAt() == kAutosavedAt);
    CHECK(l.r.session.restoredText().startsWith(QStringLiteral("Restored from autosave ")));
    // It differs from the saved file, so it reads as modified.
    CHECK(l.r.session.dirty());
    // Never a Notification (held notice) for a restore.
    for (const QList<QVariant>& args : held) CHECK(args.value(0).toString().isEmpty());
    CHECK(l.r.shell.notices().isEmpty());
    // The strip holds the words; the status line does not say them twice.
    for (const QList<QVariant>& args : said) {
        CHECK(!args.value(0).toString().startsWith(QStringLiteral("Restored from autosave")));
    }
    return 0;
}

int save_clears_the_line_and_remembers_the_session() {
    Launch l;
    CHECK(l.launch.attempt() == LaunchOutcome::Opened);
    l.r.settle();
    CHECK(l.r.session.restoredAt() != 0);
    l.r.store.value.clear();
    std::string why;
    CHECK(l.r.session.saveSession(why));
    l.r.settle();
    CHECK(l.r.session.restoredAt() == 0);
    CHECK(l.r.session.restoredText().isEmpty());
    CHECK(!l.r.session.dirty());
    CHECK(l.r.store.value == l.file);
    return 0;
}

int revert_to_saved_loads_the_file_and_sets_the_autosave_aside() {
    Launch l;
    CHECK(l.launch.attempt() == LaunchOutcome::Opened);
    l.r.settle();
    CHECK(l.r.doc.snapshot().edit->tracks.size() == 5);
    l.r.session.revertToSaved();
    l.r.settle();
    CHECK(l.r.fake.autosaves_discarded() == 1);
    CHECK(l.r.doc.snapshot().edit->tracks.size() == 4);
    CHECK(l.r.session.restoredAt() == 0);
    CHECK(!l.r.session.dirty());
    CHECK(l.r.session.sessionFile() == l.file);
    return 0;
}

int an_engine_with_a_session_is_attached_never_replaced() {
    // Untitled but edited: a second interface, a reconnect, a demo on the engine.
    {
        Launch l;
        model::SetTrackName t;
        t.track = l.r.doc.snapshot().edit->tracks.front()->id;
        t.name = "Keys";
        std::string why;
        if (!l.r.doc.submit(t, why)) std::fprintf(stderr, "submit: %s\n", why.c_str());
        CHECK(l.r.doc.can_undo());
        l.r.settle();
        const std::size_t tracks = l.r.doc.snapshot().edit->tracks.size();
        CHECK(l.launch.attempt() == LaunchOutcome::Attached);
        l.r.settle();
        CHECK(l.r.doc.snapshot().edit->tracks.size() == tracks);
        CHECK(l.r.session.sessionFile().isEmpty());
        CHECK(l.r.session.restoredAt() == 0);
    }
    // An engine whose folder is a session's own, not an Untitled one.
    {
        Launch l;
        l.r.session.setEngineFolder(l.r.dir.path() + QStringLiteral("/Somebody"), false);
        CHECK(l.launch.attempt() == LaunchOutcome::Attached);
        l.r.settle();
        CHECK(l.r.doc.snapshot().edit->tracks.size() == 4);
        CHECK(l.r.session.sessionFile().isEmpty());
    }
    return 0;
}

int a_missing_session_starts_untitled_with_a_status_line_and_no_dialog() {
    Rig r;
    SessionLaunch launch(r.session, r.store, [&r] { return r.ready(); });
    r.store.value = r.dir.path() + QStringLiteral("/Gone/Gone.sonora");
    r.connect();
    QSignalSpy said(&r.session, &SessionModel::notice);
    QSignalSpy held(&r.session, &SessionModel::openNotice);
    CHECK(launch.attempt() == LaunchOutcome::Missing);
    CHECK(said.count() == 1);
    CHECK(said.at(0).at(0).toString().contains(QStringLiteral("Gone.sonora")));
    CHECK(held.count() == 0);
    CHECK(r.session.sessionFile().isEmpty());
    CHECK(r.doc.snapshot().edit->tracks.size() == 4);
    return 0;
}

int the_preferences_turn_it_off() {
    {
        Launch l;
        CHECK(l.r.session.setPreference(QStringLiteral("reopenlast"), QStringLiteral("off")));
        CHECK(l.launch.attempt() == LaunchOutcome::Disabled);
        l.r.settle();
        CHECK(l.r.session.sessionFile().isEmpty());
        CHECK(l.r.doc.snapshot().edit->tracks.size() == 4);
    }
    {
        // Reopen without restore: the saved file opens, the autosave is left alone.
        Launch l;
        CHECK(l.r.session.setPreference(QStringLiteral("restoreautosave"), QStringLiteral("off")));
        CHECK(l.launch.attempt() == LaunchOutcome::Opened);
        l.r.settle();
        CHECK(l.r.session.sessionFile() == l.file);
        CHECK(l.r.doc.snapshot().edit->tracks.size() == 4);
        CHECK(l.r.session.restoredAt() == 0);
        CHECK(!l.r.session.dirty());
    }
    return 0;
}

int nothing_remembered_and_not_ready_do_nothing() {
    Rig r;
    bool up = false;
    SessionLaunch launch(r.session, r.store, [&up] { return up; });
    CHECK(launch.attempt() == LaunchOutcome::Waiting);
    up = true;
    CHECK(launch.attempt() == LaunchOutcome::NoLast);
    CHECK(r.session.sessionFile().isEmpty());
    return 0;
}

int an_open_with_a_newer_autosave_holds_no_notice() {
    Rig r;
    CHECK(r.connect());
    const QString file = saved_session(r);
    CHECK(!file.isEmpty());
    // The engine's autosave of the file, newer than it (a higher save
    // generation): what the old code offered with a held notice.
    model::Snapshot snap = r.doc.snapshot();
    std::string bytes, error;
    CHECK(model::serialize(snap, model::WriteInfo{"sonora-engine", 99}, bytes, error));
    const QString autosave = autosave_file_of(file);
    CHECK(QDir().mkpath(QFileInfo(autosave).absolutePath()));
    QFile out(autosave);
    CHECK(out.open(QIODevice::WriteOnly));
    out.write(bytes.data(), static_cast<qint64>(bytes.size()));
    out.close();
    CHECK(r.session.setPreference(QStringLiteral("restoreautosave"), QStringLiteral("off")));
    QSignalSpy held(&r.session, &SessionModel::openNotice);
    std::string why;
    CHECK(r.session.openSessionFile(file, true, why));
    r.settle();
    for (const QList<QVariant>& args : held) CHECK(args.value(0).toString().isEmpty());
    CHECK(r.shell.notices().isEmpty());
    return 0;
}

// `--open`: nothing is asked of the engine before its document is here, and
// the callback runs once the session is.
int a_requested_session_waits_for_the_engine() {
    Rig writer;
    CHECK(writer.connect());
    const QString file = saved_session(writer);
    CHECK(!file.isEmpty());
    Rig r;
    int opened = 0;
    RequestedOpen open(r.session, file, [&r] { return r.ready(); }, [&opened] { ++opened; });
    CHECK(open.attempt() == LaunchOutcome::Waiting);
    CHECK(opened == 0 && r.session.sessionFile().isEmpty());
    CHECK(r.connect());
    CHECK(open.attempt() == LaunchOutcome::Opened);
    CHECK(open.attempt() == LaunchOutcome::Opened && opened == 1);
    r.settle();
    CHECK(r.session.sessionFile() == file);
    CHECK(r.shell.notices().isEmpty());
    return 0;
}

// A refused `--open` holds a notice with the file and the reason; so does
// the same file from File > Open.
int a_refused_open_says_why() {
    Rig r;
    CHECK(r.connect());
    const QString file = r.dir.path() + QStringLiteral("/Broken.sonora");
    QFile out(file);
    CHECK(out.open(QIODevice::WriteOnly));
    out.write("{\"sonora_session\": ");
    out.close();
    std::string why;
    CHECK(!r.session.openSessionFile(file, true, why) && !why.empty());
    CHECK(r.shell.notices().size() == 1);
    int opened = 0;
    RequestedOpen open(r.session, file, [&r] { return r.ready(); }, [&opened] { ++opened; });
    CHECK(open.attempt() == LaunchOutcome::Refused && opened == 0);
    CHECK(r.shell.notices().size() == 1);
    const QString said = r.shell.notices().at(0);
    CHECK(said.contains(file) && said.contains(QString::fromStdString(why)));
    return 0;
}

// "Autosaved, but ..." comes with every autosave while its cause lasts; the
// panel holds the text once, however often the engine says it.
int a_repeated_engine_notice_is_held_once() {
    Rig r;
    r.shell.addNotice(QStringLiteral("Autosaved, but the backup folder is nearly full"));
    r.shell.addNotice(QStringLiteral("Autosaved, but the backup folder is nearly full"));
    r.shell.addNotice(QStringLiteral("Autosave failed: disk full"));
    CHECK(r.shell.notices().size() == 2);
    r.shell.dismissNotice(0);
    r.shell.addNotice(QStringLiteral("Autosaved, but the backup folder is nearly full"));
    CHECK(r.shell.notices().size() == 2);
    // Any other event is kept each time: a second refusal did happen.
    r.shell.addNotice(QStringLiteral("Sample edit refused: x"));
    r.shell.addNotice(QStringLiteral("Sample edit refused: x"));
    CHECK(r.shell.notices().size() == 4);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    int rc = 0;
    rc |= a_fresh_engine_restores_the_newer_autosave();
    rc |= save_clears_the_line_and_remembers_the_session();
    rc |= revert_to_saved_loads_the_file_and_sets_the_autosave_aside();
    rc |= an_engine_with_a_session_is_attached_never_replaced();
    rc |= a_missing_session_starts_untitled_with_a_status_line_and_no_dialog();
    rc |= the_preferences_turn_it_off();
    rc |= nothing_remembered_and_not_ready_do_nothing();
    rc |= an_open_with_a_newer_autosave_holds_no_notice();
    rc |= a_requested_session_waits_for_the_engine();
    rc |= a_refused_open_says_why();
    rc |= a_repeated_engine_notice_is_held_once();
    if (rc == 0) std::printf("ok\n");
    return rc;
}
