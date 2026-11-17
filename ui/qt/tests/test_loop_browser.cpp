// SPDX-License-Identifier: GPL-3.0-or-later
//
// LoopBrowserModel on the contract's fakes: filters, tempo match, audition
// toggle and refusal, insert and its refusals held as a notice, and the QML
// panel loading against the model.
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QVariantMap>
#include <cmath>
#include <cstdio>
#include <vector>

#include "control_adapter.h"
#include "key_router.h"
#include "loop_browser_host.h"
#include "loop_browser_model.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/loops/fake_loops.h"
#include "sonora/wav_writer.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

loops::LoopEntry loop(const char* id, const char* cat, double bpm, const char* key,
                      const char* path = "x.wav") {
    loops::LoopEntry e;
    e.id = id;
    e.name = std::string("Loop ") + id;
    e.path = path;
    e.category = cat;
    e.bpm = bpm;
    e.key = key;
    return e;
}

struct Rig {
    loops::FakeLoopSource source{{loop("a", "Drums", 120, ""), loop("b", "Bass", 121, "A min"),
                                  loop("c", "Drums", 90, "", ""), loop("d", "Bass", 0, "E min")}};
    loops::FakeLoopAudition audition;
    loops::FakeLoopInserter inserter;
    int track = 1;
    LoopBrowserModel model{source, audition, inserter,
                           {[] { return 120.0; }, [this] { return track; }, [] { return 480; }}};
};

int filters() {
    Rig r;
    CHECK(r.model.filtered().size() == 4);
    r.model.setCategory("Drums");
    CHECK(r.model.filtered().size() == 2);
    r.model.setCategory("");
    r.model.setKey("A min");
    CHECK(r.model.filtered().size() == 1 && r.model.filtered()[0].id == "b");
    r.model.setKey("");
    r.model.setMatchTempo(true);  // 120 +-5 %: a and b; c (90) and d (unknown) drop
    CHECK(r.model.filtered().size() == 2);
    r.model.setTolerance(0);
    CHECK(r.model.filtered().size() == 1 && r.model.filtered()[0].id == "a");
    CHECK(r.model.summary() == "1 of 4 loops");
    return 0;
}

int audition_and_refusal() {
    Rig r;
    CHECK(r.model.audition("a"));
    CHECK(r.model.auditioningId() == "a" && r.audition.session_bpm_ == 120.0);
    CHECK(r.model.audition("a"));  // second press stops
    CHECK(r.model.auditioningId().isEmpty());
    // c has no file: refused, held, never shown as playing.
    CHECK(!r.model.audition("c"));
    CHECK(r.model.auditioningId().isEmpty());
    CHECK(!r.model.notice().isEmpty());
    r.model.dismissNotice();
    CHECK(r.model.notice().isEmpty());
    return 0;
}

int insert() {
    Rig r;
    CHECK(!r.model.insertSelected());  // nothing selected
    CHECK(!r.model.notice().isEmpty());
    r.model.select("b");
    CHECK(r.model.insertSelected());
    CHECK(r.inserter.calls_.size() == 1 && r.inserter.calls_[0].id == "b" &&
          r.inserter.calls_[0].track == 1 && r.inserter.calls_[0].position == 480);
    r.track = -1;
    CHECK(r.model.insertEntry("b") && r.inserter.calls_.size() == 2 &&
          r.inserter.calls_[1].track == -1);  // no track selected: a new one
    r.track = 9;  // the inserter refuses an unknown track
    r.model.dismissNotice();
    CHECK(!r.model.insertEntry("b") && !r.model.notice().isEmpty());
    // A selection the filter dropped is no selection.
    r.track = 1;
    r.model.setCategory("Drums");
    CHECK(r.model.selectedId().isEmpty());
    return 0;
}

int qml() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/LoopBrowser.qml")));
    QVariantMap props;
    props.insert("browser", QVariant::fromValue(static_cast<QObject*>(&r.model)));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    CHECK(o->findChild<QObject*>("loopList") != nullptr);
    CHECK(o->findChild<QObject*>("loopInsert") != nullptr);
    delete o;
    return 0;
}

// ---- the host's wiring of the stretch (ADR-0275) ---------------------------
// LoopBrowserHost over a fake engine: Insert Loop must reach the engine's
// wire as audio.elastic when Hello announces it, and say "not stretched"
// when it does not.

bool write_loop(const QString& path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    WavWriter w;
    if (!w.open(path.toStdString(), 44100, 1, WavWriter::Format::Int24, 0)) return false;
    std::vector<float> buf(44100);
    for (std::size_t i = 0; i < buf.size(); ++i) buf[i] = static_cast<float>(0.4 * std::sin(0.05 * i));
    return w.write(buf.data(), 44100) && w.close();
}

struct HostRig {
    api::testing::FakeEngine fake;
    ControlAdapter engine;
    ReplicaDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session;
    KeyRouter router;
    ShellModel shell;
    QTemporaryDir folder;

    static api::testing::FakeEngine::Config config(bool elastic) {
        api::testing::FakeEngine::Config c;
        c.tracks = 6;
        if (elastic) c.capabilities.push_back(api::kCapabilityElastic);
        return c;
    }
    explicit HostRig(bool elastic)
        : fake(config(elastic)),
          engine(fake),
          doc([this](const api::ModelRequest& r) { return engine.submitModel(r); }, make_empty_session(6, 48000)),
          session(doc, peaks, true),
          router(KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                 [this](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); }),
          shell(engine, router) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u, const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        router.prepare({});
        session.setEngineFolder(folder.path());
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    bool connect() {
        std::string error, why;
        if (!engine.connect(error)) return false;
        settle();
        if (!doc.synced()) return false;
        // The fake refuses a track past those it started with: free room.
        for (int i = 0; i < 4; ++i) {
            if (!doc.submit(model::RemoveTrack{doc.snapshot().edit->tracks.back()->id}, why)) return false;
            settle();
        }
        return doc.synced();
    }
};

// Inserts a 90 bpm loop into the 120 bpm session; true when its region landed.
bool host_inserts_a_90_bpm_loop(HostRig& r, QString& notice) {
    if (!r.connect()) return std::fprintf(stderr, "step: connect\n"), false;
    if (!write_loop(r.folder.path() + "/loops/Dusty Kit 90bpm.wav")) return std::fprintf(stderr, "step: wav\n"), false;
    LoopBrowserHost host(r.session, r.shell);
    // Bounded by progress, never by the clock: the scan and the copy end.
    while (host.scanning()) QCoreApplication::processEvents();
    if (host.model().filtered().size() != 1) {
        std::fprintf(stderr, "step: %zu entries\n", host.model().filtered().size());
        return false;
    }
    // The selected track is the mono "Audio 1": the loop lands on it.
    const auto regions = [&r] {
        const Playlist* p = active_playlist(r.doc.snapshot().edit->tracks.front().get());
        return p == nullptr ? std::size_t{0} : p->regions.size();
    };
    const std::size_t before = regions();
    if (!host.model().insertEntry(QString::fromStdString(host.model().filtered()[0].id))) {
        std::fprintf(stderr, "step: insert refused: %s\n", qPrintable(host.model().notice()));
        return false;
    }
    // The insert ends with a held notice, stretched or not.
    for (long spins = 0; spins < 3000000 && host.model().notice().isEmpty(); ++spins) {
        QCoreApplication::processEvents();
        r.settle();
    }
    r.settle();
    notice = host.model().notice();
    return regions() == before + 1;
}

int host_sends_one_elastic_when_the_tempo_differs() {
    HostRig r(true);
    QString notice;
    CHECK(host_inserts_a_90_bpm_loop(r, notice));
    CHECK(r.fake.elastic_log().size() == 1);
    CHECK(notice.contains(QStringLiteral("stretching it to the session tempo")));
    return 0;
}

int host_without_the_capability_keeps_the_unstretched_notice() {
    HostRig r(false);
    QString notice;
    CHECK(host_inserts_a_90_bpm_loop(r, notice));
    CHECK(r.fake.elastic_log().empty());
    CHECK(notice.contains(QStringLiteral("stayed at its own tempo")));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    int failed = 0;
    failed += filters();
    failed += audition_and_refusal();
    failed += insert();
    failed += qml();
    failed += host_sends_one_elastic_when_the_tempo_differs();
    failed += host_without_the_capability_keeps_the_unstretched_notice();
    if (failed == 0) std::printf("test_loop_browser: all passed\n");
    return failed == 0 ? 0 : 1;
}
