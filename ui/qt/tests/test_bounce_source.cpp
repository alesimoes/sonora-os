// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bounce Source and MP3 in the Bounce window (ADR-0263), in the real QML over
// FakeEngine's wire: the chooser lists Main, the buses the tracks go out on and
// Selected tracks; a bus or tracks source is sent as source= (and each=1),
// renders offline only, and says why; MP3 has its bitrate rows and reaches the
// engine as file=mp3; the Mode choice follows the inserts (ADR-0305: Offline runs them, a
// real-time-only one or an old engine turns Offline off with its reason, the
// speed shows); the button reads "Bounce in real time" once Real time is chosen;
// without the capability only Main is offered; the choice resets on reopen.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "insert_model.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr int kTracks = 4;
constexpr int kGain = 0;   // the fake catalog's mono plug-in
constexpr int kBridged = 2;   // its compressor, bridged to Windows (real time only)

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

// A click as the button's own signal: geometry is the other tests' business.
void press(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    if (item != nullptr) QMetaObject::invokeMethod(item, "clicked", Q_ARG(QVariant, QVariant()));
    QCoreApplication::processEvents();
}

bool shown(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr && item->isVisible();
}

// A row of a drop-down: it exists when the list offers it, visible or not.
bool listed(QQuickItem* win, const char* name) {
    return named(win, QString::fromLatin1(name)) != nullptr;
}

QString text_of(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr ? item->property("text").toString() : QStringLiteral("<none>");
}

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(kTracks, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    std::string sent;
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         if (c == "mix.bounce") sent = ctx.argument;
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    QTemporaryDir dir;
    QQuickView view;

    static api::testing::FakeEngine::Config config(bool source, bool with_inserts) {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        if (!source) c.capabilities = {api::kCapabilityBounce, api::kCapabilityStems};
        if (with_inserts) c.capabilities.push_back(api::kCapabilityBounceOfflineInserts);
        return c;
    }
    explicit Rig(bool source = true, bool with_inserts = false) : fake(config(source, with_inserts)) {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) {
            inserts.onCatalog(c);
            session.setBounceCatalog(c);
        };
        shell.setPluginSinks(std::move(sinks));
        session.installCommands(router.local());
        router.prepare({});
    }
    bool start() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    QQuickItem* open() {
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&shell)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        view.resize(1280, 1300);
        view.show();
        if (view.status() != QQuickView::Ready || !QTest::qWaitForWindowExposed(&view)) return nullptr;
        shell.invoke(QStringLiteral("window.bounce"), -1);
        QQuickItem* win = named(view.rootObject(), QStringLiteral("bounceWindow"));
        return win != nullptr && win->isVisible() ? win : nullptr;
    }
    api::BounceOptions parsed(std::string& why) {
        api::BounceOptions o;
        api::parse_bounce_argument(sent, o, why);
        return o;
    }
};

int source_rows_and_arguments() {
    Rig r;
    CHECK(r.start());
    // Tracks 1 and 2 go out on a bus; 3 and 4 on the master.
    std::string why;
    model::AddBus bus;
    bus.bus = r.doc.reserve_id();
    bus.name = "Verb";
    CHECK(r.doc.submit(bus, why));
    r.settle();
    for (int i = 0; i < 2; ++i) {
        model::SetOutput out;
        out.strip = r.session.trackIdAt(i);
        out.output = bus.bus;
        CHECK(r.doc.submit(out, why));
    }
    r.settle();

    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    const std::string bus_name = "bounceSrcOut_" + std::to_string(bus.bus);
    CHECK(listed(win, "bounceSrcMain") && listed(win, "bounceSrcTracks"));
    CHECK(listed(win, bus_name.c_str()));
    CHECK(named(win, QString::fromStdString(bus_name))->property("text").toString() ==
          QStringLiteral("Bus 1 - Verb"));
    CHECK(text_of(win, "bounceSourceHelp").startsWith(QStringLiteral("One file: the main mix")));
    // The fixed Offline / Real time sentence is always there.
    CHECK(text_of(win, "bounceModeHelp").startsWith(QStringLiteral("Offline renders the session without playing it and runs plug-in inserts,")));
    CHECK(!shown(win, "bounceEachChoice") && !shown(win, "bounceRealTimeWhy"));

    // Main is the default and sends no source word beyond main.
    press(win, "bounceStart");
    std::string err;
    api::BounceOptions o = r.parsed(err);
    CHECK(o.source.kind == api::BounceSourceKind::Main && !o.each && o.file == api::BounceFile::Bwf);
    r.settle();
    r.settle();
    press(win, "bounceDismiss");

    // A bus: everything going out on it, one file, offline only.
    win->setProperty("realTime", true);
    press(win, bus_name.c_str());
    CHECK(win->property("sourceKind").toString() == QStringLiteral("output"));
    CHECK(!win->property("realTime").toBool());
    CHECK(!named(win, QStringLiteral("bounceRealTime"))->property("available").toBool());
    CHECK(shown(win, "bounceRealTimeWhy"));
    CHECK(text_of(win, "bounceSourceHelp").contains(QStringLiteral("everything going out on Bus 1 - Verb")));
    press(win, "bounceStart");
    o = r.parsed(err);
    CHECK(o.source.kind == api::BounceSourceKind::Output && o.source.ids.size() == 1 &&
          o.source.ids[0] == bus.bus && !o.each && o.mode == api::BounceMode::Offline);
    r.settle();
    r.settle();
    press(win, "bounceDismiss");

    // One file per output: the buses are ticked in a list of their own, and
    // choosing a ticked bus again in the drop-down does not take it out.
    press(win, bus_name.c_str());
    press(win, "bounceEach");
    CHECK(shown(win, "bounceSrcOutList"));
    press(win, bus_name.c_str());
    CHECK(win->property("outputsOn").toList().size() == 1);
    press(win, ("bounceSrcOutTick_" + std::to_string(bus.bus)).c_str());
    CHECK(win->property("outputsOn").toList().isEmpty());
    CHECK(!named(win, QStringLiteral("bounceStart"))->property("available").toBool());

    // Selected tracks, summed: all ticked ones, one file.
    press(win, "bounceSrcTracks");
    press(win, "bounceSummed");
    CHECK(shown(win, "bounceSrcTrackList") && shown(win, "bounceEachChoice"));
    press(win, "bounceSrcTrack_0");
    press(win, "bounceSrcTrack_1");
    press(win, "bounceStart");
    o = r.parsed(err);
    CHECK(o.source.kind == api::BounceSourceKind::Tracks && !o.each);
    CHECK(o.source.ids.size() >= 1);
    r.settle();
    r.settle();
    press(win, "bounceDismiss");

    // One file each: each=1, and normalise is off (stems are never normalised).
    win->setProperty("tracksOn", QVariantList{0, 1, 2});
    press(win, "bounceEach");
    CHECK(text_of(win, "bounceSourceHelp").startsWith(QStringLiteral("3 files, one per track")));
    CHECK(!named(win, QStringLiteral("bounceNormalise"))->property("available").toBool());
    CHECK(!named(win, QStringLiteral("bounceNormalise"))->property("active").toBool());
    CHECK(!named(win, QStringLiteral("bounceTargetUp"))->property("available").toBool());
    CHECK(text_of(win, "bounceNormaliseHint").startsWith(QStringLiteral("Does not apply")));
    press(win, "bounceStart");
    o = r.parsed(err);
    CHECK(o.each && o.source.ids.size() == 3 && !o.normalise);
    r.settle();
    r.settle();
    press(win, "bounceDismiss");

    // Nothing ticked: refused before it leaves, not a silent Main.
    win->setProperty("tracksOn", QVariantList{});
    CHECK(!named(win, QStringLiteral("bounceStart"))->property("available").toBool());
    CHECK(text_of(win, "bounceSourceHelp").contains(QStringLiteral("Tick at least one track")));

    // Reopening starts from Main: per-session state does not carry over.
    r.shell.invoke(QStringLiteral("window.bounce"), -1);
    CHECK(QTest::qWaitFor([&]() { return !win->isVisible(); }));
    r.shell.invoke(QStringLiteral("window.bounce"), -1);
    CHECK(QTest::qWaitFor([&]() { return win->isVisible(); }));
    CHECK(win->property("sourceKind").toString() == QStringLiteral("main") && !win->property("each").toBool());
    return 0;
}

int mp3_rows() {
    Rig r;
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(listed(win, "bounceFile_mp3") && !shown(win, "bounceMp3Rates"));
    press(win, "bounceFile_mp3");
    CHECK(shown(win, "bounceMp3Rates") && !shown(win, "bounceBitrate") && !shown(win, "bounceDepth"));
    CHECK(listed(win, "bounceMp3Kbps_320") && listed(win, "bounceMp3Kbps_256") &&
          listed(win, "bounceMp3Kbps_192") && listed(win, "bounceMp3Vbr_0") && listed(win, "bounceMp3Vbr_2"));
    CHECK(named(win, QStringLiteral("bounceMp3Kbps_320"))->property("active").toBool());
    CHECK(text_of(win, "bounceFileHelp").contains(QStringLiteral("above that the engine refuses it")));
    std::string err;
    press(win, "bounceStart");
    api::BounceOptions o = r.parsed(err);
    CHECK(o.file == api::BounceFile::Mp3 && o.bitrate_kbps == 320 && o.vbr == api::kBounceNoVbr);
    r.settle();
    r.settle();
    press(win, "bounceDismiss");
    press(win, "bounceMp3Kbps_192");
    press(win, "bounceStart");
    o = r.parsed(err);
    CHECK(o.bitrate_kbps == 192);
    r.settle();
    r.settle();
    press(win, "bounceDismiss");
    press(win, "bounceMp3Vbr_2");
    press(win, "bounceStart");
    o = r.parsed(err);
    CHECK(o.file == api::BounceFile::Mp3 && o.vbr == 2 && o.bitrate_kbps == 0);
    CHECK(r.sent.find("bitrate=") == std::string::npos);
    return 0;
}

bool enabled(QQuickItem* win, const char* name) {
    return named(win, QString::fromLatin1(name))->property("available").toBool();
}

// ADR-0305, state B: the engine runs inserts offline and none is real time
// only, so Offline stays the default with no reason line.
int offline_runs_inserts() {
    Rig r(true, true);
    CHECK(r.start());
    CHECK(r.shell.bounceInsertsOffline());
    std::string why;
    CHECK(r.inserts.controller().add(0, 0, kGain, why));
    r.settle();
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(!shown(win, "bounceOfflineReason"));
    CHECK(enabled(win, "bounceOffline") && enabled(win, "bounceRealTime"));
    CHECK(text_of(win, "bounceStart") == QStringLiteral("Bounce"));
    CHECK(win->property("realTime").toBool() == false);
    press(win, "bounceStart");
    api::BounceOptions o = r.parsed(why);
    CHECK(o.mode == api::BounceMode::Offline);
    return 0;
}

// State C: a bridged plug-in runs in real time only, so Offline is off with
// its reason and Real time is selected; removing the insert gives Offline back.
int real_time_only_insert() {
    Rig r(true, true);
    CHECK(r.start());
    std::string why;
    CHECK(r.inserts.controller().add(0, 0, kBridged, why));
    r.settle();
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(shown(win, "bounceOfflineReason"));
    CHECK(text_of(win, "bounceOfflineReason").contains(QStringLiteral("runs in real time only")));
    CHECK(!enabled(win, "bounceOffline") && enabled(win, "bounceRealTime"));
    CHECK(win->property("realTime").toBool());
    CHECK(text_of(win, "bounceStart") == QStringLiteral("Bounce in real time"));
    return 0;
}

// State D: an engine without the capability does not run inserts offline.
int engine_without_offline_inserts() {
    Rig r(true, false);
    CHECK(r.start());
    CHECK(!r.shell.bounceInsertsOffline());
    std::string why;
    CHECK(r.inserts.controller().add(0, 0, kGain, why));
    r.settle();
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(text_of(win, "bounceOfflineReason") ==
          QStringLiteral("Offline does not run plug-in inserts on this engine. Real time is selected."));
    CHECK(!enabled(win, "bounceOffline") && win->property("realTime").toBool());
    return 0;
}

// The speed is shown from 10 % on, in Offline, from a measured figure only.
int offline_speed() {
    Rig r(true, true);
    CHECK(r.start());
    double now = 100.0;
    r.shell.setBounceClock([&now] { return now; });
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    now = 100.0;
    r.shell.startBounceFrom(false, QStringLiteral("bwf"), 24, 0, QStringLiteral("auto"), false, -16.0,
                            QString(), 0, -1, QStringLiteral("main"), QVariantList{}, false, 0,
                            48000 * 100, 0);
    now = 120.0;   // 20 s of wall time
    r.shell.tick();
    CHECK(r.shell.bounceRunning() && r.shell.bounceProgress() == 0.5);
    // Half of 100 s of audio in 20 s: 2.5x.
    CHECK(r.shell.bounceSpeed() > 2.49 && r.shell.bounceSpeed() < 2.51);
    CHECK(shown(win, "bounceSpeed"));
    CHECK(text_of(win, "bounceSpeed") == QStringLiteral("Offline 2.5x real time"));
    r.shell.tick();   // Done
    CHECK(r.shell.bounceSpeed() == 0.0 && !shown(win, "bounceSpeed"));
    // Real time shows none.
    r.shell.startBounceFrom(true, QStringLiteral("bwf"), 24, 0, QStringLiteral("auto"), false, -16.0,
                            QString(), 0, -1, QStringLiteral("main"), QVariantList{}, false, 0,
                            48000 * 100, 0);
    now = 140.0;
    r.shell.tick();
    CHECK(r.shell.bounceSpeed() == 0.0 && !shown(win, "bounceSpeed"));
    return 0;
}

int without_the_capability() {
    Rig r(false);
    CHECK(r.start());
    CHECK(!r.shell.bounceSourceAvailable());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(listed(win, "bounceSrcMain") && !listed(win, "bounceSrcTracks") && !shown(win, "bounceEachChoice"));
    CHECK(text_of(win, "bounceSourceHelp").startsWith(QStringLiteral("This engine bounces the main mix only")));
    // The old Export Stems section stays for it.
    CHECK(shown(win, "stemsStart"));
    // And nothing but Main is ever sent.
    r.shell.startBounceFrom(false, QStringLiteral("bwf"), 24, 0, QStringLiteral("auto"), false, -16.0,
                            QString(), 0, -1, QStringLiteral("tracks"), QVariantList{1}, false);
    CHECK(r.shell.bounceRefusal().contains(QStringLiteral("main mix only")) && r.sent.empty());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (source_rows_and_arguments()) return 1;
    if (mp3_rows()) return 1;
    if (offline_runs_inserts()) return 1;
    if (real_time_only_insert()) return 1;
    if (engine_without_offline_inserts()) return 1;
    if (offline_speed()) return 1;
    if (without_the_capability()) return 1;
    std::printf("ui bounce source: ok\n");
    return 0;
}
