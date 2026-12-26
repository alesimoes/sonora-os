// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Bounce Mix (ui.mixer.bounce), in the real QML over FakeEngine's
// wire: the File menu opens the window through window.bounce; the choices
// reach the engine as mix.bounce's argument; progress shows while it runs;
// how it ended is a held notice in the footer, not the status line, until the
// window's Dismiss puts it away; a refusal is held in the window.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/stems.h"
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

constexpr uint32_t kRate = 48000;

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

int g_qml_errors = 0;

void count_qml_errors(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (msg.contains(QStringLiteral("ReferenceError")) || msg.contains(QStringLiteral("TypeError"))) {
        ++g_qml_errors;
    }
    // Keep the default output so a failure shows what the QML said.
    qt_message_output(type, ctx, msg);
}

// Positioners and bindings re-lay out from queued events, so after a change
// the item can still be where it was a moment ago. A click goes to the
// centre once it is visible, enabled and has stayed put over two passes of
// the event loop: progress on the scene, not a delay.
QPoint settled_centre(QQuickView& view, QQuickItem* item) {
    QPoint last(-1, -1);
    int stable = 0;
    QPoint now;
    (void)QTest::qWaitFor([&]() {
        // Polish runs at render time: grab so a row that just appeared or
        // moved has its place before it is read.
        view.grabWindow();
        QCoreApplication::sendPostedEvents(nullptr, 0);
        QCoreApplication::processEvents();
        now = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        stable = (now == last && item->isVisible() && item->isEnabled()) ? stable + 1 : 0;
        last = now;
        return stable >= 2;
    });
    return now;
}

void click(QQuickView& view, QQuickItem* item) {
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, settled_centre(view, item));
}

// A drop-down choice as the operator makes it: open the field, click the row.
// Bounded repeat, for the press that lands while the scene re-lays out.
void pick(QQuickView& view, QQuickItem* win, const char* field, const char* row) {
    QQuickItem* box = named(win, QString::fromLatin1(field));
    for (int attempt = 0; box != nullptr && attempt < 5; ++attempt) {
        if (!box->property("open").toBool()) click(view, box);
        QCoreApplication::processEvents();
        QQuickItem* item = named(win, QString::fromLatin1(row));
        if (item == nullptr || !item->isVisible()) continue;
        click(view, item);
        QCoreApplication::processEvents();
        if (!box->property("open").toBool()) return;
    }
}

QString text_of(QQuickItem* root, const char* name) {
    QQuickItem* item = named(root, QString::fromLatin1(name));
    return item != nullptr ? item->property("text").toString() : QStringLiteral("<none>");
}

int bounce_window_over_the_fake_engine() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 4;
    // An engine with stems but without "mix.bounce.source": the window keeps
    // its Export Stems section (test_bounce_source.cpp covers the source one).
    cfg.capabilities = {api::kCapabilityBounce, api::kCapabilityStems};
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));

    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(4, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    std::string sent_argument;
    std::string sent_stems;
    KeyRouter router(map, engine.info().implemented_commands,
                     [&](const std::string& c, const CommandContext& ctx) {
                         if (c == "mix.bounce") sent_argument = ctx.argument;
                         if (c == "mix.stems") sent_stems = ctx.argument;
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.tick();
    CHECK(model.bounceAvailable() && model.bounceState() == -1);
    const int base = model.notices().size();   // what the shell holds already

    QQuickView view;
    // The root follows the view, as in the application (main.cpp). The Bounce
    // window with its Stems section is about 1000 px tall: in a shorter view the
    // footer and the toast stack above it stand across the window, and a held
    // toast takes the click meant for the Export Stems button.
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    // 1400: the Source chooser (ADR-0263) makes the window taller still.
    view.resize(1280, 1400);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();
    CHECK(root->height() == 1400);
    // The whole Bounce window is above the toast stack's floor.
    CHECK(named(root, QStringLiteral("bounceLoader"))->y() + named(root, QStringLiteral("bounceWindow"))->height()
          < root->height());

    // File > Bounce Mix… opens it.
    QQuickItem* win = named(root, QStringLiteral("bounceWindow"));
    CHECK(win != nullptr && !win->isVisible());
    click(view, named(root, QStringLiteral("fileMenuButton")));
    QQuickItem* item = named(root, QStringLiteral("fileBounceMix"));
    CHECK(QTest::qWaitFor([&]() { return item->isVisible(); }));
    click(view, item);
    CHECK(session.bounceOpen() && win->isVisible());
    // Owner's default (2026-12-08): normalise on, -9 LUFS.
    CHECK(win->property("normalise").toBool());
    CHECK(text_of(win, "bounceTargetValue") == QStringLiteral("-9 LUFS"));
    CHECK(text_of(win, "bounceNormaliseHint").contains(QStringLiteral("never raises peaks past -1 dBFS")));
    CHECK(text_of(win, "bounceNormaliseHint").contains(QStringLiteral("below -9 LUFS")));

    // The choices are the argument: real time, 32-bit float, normalise to
    // -11 LUFS, a name.
    click(view, named(win, QStringLiteral("bounceRealTime")));
    pick(view, win, "bounceDepth", "bounceFloat32");
    CHECK(win->property("bits").toInt() == 32);
    pick(view, win, "bounceFileFormat", "bounceFile_aiff");
    // AIFF holds no float: the depth falls back to 24 and the button is off.
    CHECK(win->property("bits").toInt() == 24);
    // The greyed 32-bit float says why; the destination and the range are shown.
    CHECK(named(win, QStringLiteral("bounceFloat32Why"))->isVisible());
    CHECK(text_of(win, "bounceDestination").contains(QStringLiteral("Bounced Files")));
    CHECK(text_of(win, "bounceTitle").contains(QStringLiteral("whole session")));
    pick(view, win, "bounceDepth", "bounceInt16");
    pick(view, win, "bounceSampleRate", "bounceRate_44100");
    pick(view, win, "bounceDitherChoice", "bounceDither_shaped");
    click(view, named(win, QStringLiteral("bounceTargetDown")));
    click(view, named(win, QStringLiteral("bounceTargetDown")));
    CHECK(text_of(win, "bounceTargetValue") == QStringLiteral("-11 LUFS"));
    CHECK(text_of(win, "bounceNormaliseHint").contains(QStringLiteral("below -11 LUFS")));
    named(win, QStringLiteral("bounceName"))->setProperty("text", QStringLiteral("Take 2"));
    click(view, named(win, QStringLiteral("bounceStart")));
    api::BounceOptions sent;
    std::string why;
    CHECK(api::parse_bounce_argument(sent_argument, sent, why));
    CHECK(sent.mode == api::BounceMode::RealTime && sent.format == api::BounceFormat::Int16);
    CHECK(sent.file == api::BounceFile::Aiff && sent.sample_rate == 44100);
    CHECK(sent.dither == api::BounceDither::Shaped);
    CHECK(sent.normalise && sent.target_lufs == -11.0 && sent.name == "Take 2");
    CHECK(sent.start == 0 && sent.end == 0);

    // Running: the fake says half, then Done on the next poll.
    model.tick();
    CHECK(model.bounceRunning() && model.bounceProgress() == 0.5);
    CHECK(named(win, QStringLiteral("bounceProgress"))->isVisible());
    CHECK(model.notices().size() == base);
    model.tick();
    CHECK(model.bounceState() == static_cast<int>(api::BounceState::Done));
    CHECK(!model.bounceRunning());

    // Done is a held notice, not the status line, and stays after the
    // status line has cleared.
    CHECK(model.notices().size() == base + 1 && model.notices().last().startsWith(QStringLiteral("Bounced to ")));
    CHECK(!model.statusText().contains(QStringLiteral("Bounced")));
    QQuickItem* result = named(win, QStringLiteral("bounceResult"));
    CHECK(result->isVisible() && text_of(win, "bounceResult").contains(QStringLiteral("Bounce_01.aiff")));
    QTest::qWait(2700);
    model.tick();
    CHECK(model.notices().size() == base + 1);

    // A second request while one runs is refused, and the reason is held in
    // the window.
    model.startBounce(false, QStringLiteral("bwf"), 24, 0, QStringLiteral("auto"), false, -16.0, QString());
    model.startBounce(false, QStringLiteral("bwf"), 24, 0, QStringLiteral("auto"), false, -16.0, QString());
    model.tick();
    CHECK(model.bounceRefusal().contains(QStringLiteral("already running")));
    QQuickItem* refusal = named(win, QStringLiteral("bounceRefusal"));
    CHECK(refusal->isVisible());
    // Cancelling ends it with its own held notice.
    click(view, named(win, QStringLiteral("bounceCancel")));
    model.tick();
    CHECK(model.bounceState() == static_cast<int>(api::BounceState::Cancelled));
    CHECK(model.notices().size() == base + 1 && model.notices().last().startsWith(QStringLiteral("Bounce stopped")));

    // Dismiss puts the notice away.
    click(view, named(win, QStringLiteral("bounceDismiss")));
    CHECK(model.notices().size() == base && model.bounceState() == -1);

    // A real-time bounce with the transport rolling is refused by the engine;
    // its words are shown in the window (held, not the status line) and the
    // next action clears them.
    CommandContext none;
    CHECK(engine.send("transport.play", none) != 0);
    model.tick();
    model.startBounce(true, QStringLiteral("bwf"), 24, 0, QStringLiteral("auto"), false, -16.0, QString());
    model.tick();
    CHECK(model.bounceRefusal().contains(QStringLiteral("stop the transport")));
    CHECK(refusal->isVisible());
    CHECK(text_of(win, "bounceRefusal").contains(QStringLiteral("stop the transport")));
    CHECK(model.bounceState() == -1);
    model.startBounce(false, QStringLiteral("bwf"), 24, 0, QStringLiteral("auto"), false, -16.0, QString());
    CHECK(model.bounceRefusal().isEmpty());
    CHECK(engine.send("mix.bounce_cancel", none) != 0);

    // Export Stems: the section is there, the checked tracks are the ids sent.
    model.tick();   // the cancel sent straight to the engine above
    CHECK(model.stemsAvailable() && !model.bounceRunning());
    CHECK(named(win, QStringLiteral("stemsStart"))->isVisible());
    // The bounce above left the window on real time, where stems are refused.
    click(view, named(win, QStringLiteral("bounceOffline")));
    click(view, named(win, QStringLiteral("stemsTrack_1")));   // leave track 1 out
    pick(view, win, "bounceFileFormat", "bounceFile_wav");
    named(win, QStringLiteral("bounceName"))->setProperty("text", QStringLiteral("Mix"));
    sent_stems.clear();
    click(view, named(win, QStringLiteral("stemsStart")));
    api::StemsOptions stems;
    CHECK(api::parse_stems_argument(sent_stems, stems, why));
    CHECK(stems.by == api::StemsBy::Track && stems.base.name == "Mix");
    CHECK(stems.base.file == api::BounceFile::Wav && stems.base.mode == api::BounceMode::Offline);
    CHECK(stems.tracks.size() == 3);
    for (const uint64_t id : stems.tracks) CHECK(id != session.trackIdAt(1));
    model.tick();
    CHECK(model.bounceRunning());
    model.tick();
    // Done names the folder and the files, held until dismissed.
    CHECK(model.notices().size() == base + 1);
    const QString done = model.notices().last();
    CHECK(done.contains(QStringLiteral("Bounced Files/Mix Stems")) && done.contains(QStringLiteral("3 files")));
    CHECK(text_of(win, "bounceResult").contains(QStringLiteral("Mix Stems")));
    QTest::qWait(2700);
    model.tick();
    CHECK(model.notices().size() == base + 1);
    click(view, named(win, QStringLiteral("bounceDismiss")));
    CHECK(model.notices().size() == base);

    // Real time is refused, loudly and held; the button is off in the window.
    model.startStems(true, QStringLiteral("output"), {}, QStringLiteral("bwf"), 24, 0,
                     QStringLiteral("auto"), QString());
    model.tick();
    CHECK(model.bounceRefusal().contains(QStringLiteral("offline only")));
    CHECK(named(win, QStringLiteral("bounceRefusal"))->isVisible());
    click(view, named(win, QStringLiteral("bounceRealTime")));
    CHECK(named(win, QStringLiteral("stemsRealTimeNote"))->isVisible());
    CHECK(!named(win, QStringLiteral("stemsStart"))->property("available").toBool());
    click(view, named(win, QStringLiteral("bounceOffline")));

    // Cancel reuses mix.bounce_cancel.
    model.startStems(false, QStringLiteral("output"), {}, QStringLiteral("bwf"), 24, 0,
                     QStringLiteral("auto"), QString());
    model.tick();
    click(view, named(win, QStringLiteral("bounceCancel")));
    model.tick();
    CHECK(model.bounceState() == static_cast<int>(api::BounceState::Cancelled));
    CHECK(model.notices().last().startsWith(QStringLiteral("Stems stopped")));
    click(view, named(win, QStringLiteral("bounceDismiss")));

    // Opus and Ogg (ADR-0182): a bitrate row instead of depth, rate and
    // dither; the window's 44.1k left from above is not sent with them.
    CHECK(!named(win, QStringLiteral("bounceBitrate"))->isVisible());
    pick(view, win, "bounceFileFormat", "bounceFile_opus");
    CHECK(named(win, QStringLiteral("bounceBitrate"))->isVisible());
    CHECK(!named(win, QStringLiteral("bounceDepth"))->isVisible());
    CHECK(!named(win, QStringLiteral("bounceSampleRate"))->isVisible());
    CHECK(!named(win, QStringLiteral("bounceDitherChoice"))->isVisible());
    CHECK(text_of(win, "bounceFileHelp").contains(QStringLiteral("48 kHz")));
    named(win, QStringLiteral("bounceName"))->setProperty("text", QString());
    sent_argument.clear();
    click(view, named(win, QStringLiteral("bounceStart")));
    CHECK(sent_argument.find("file=opus") != std::string::npos);
    CHECK(sent_argument.find("bitrate=128") != std::string::npos);
    CHECK(api::parse_bounce_argument(sent_argument, sent, why));
    CHECK(sent.file == api::BounceFile::Opus && sent.bitrate_kbps == 128 && sent.sample_rate == 0);
    model.tick();
    model.tick();
    click(view, named(win, QStringLiteral("bounceDismiss")));
    // Called with no bitrate, as an older caller does: the default is sent.
    sent_argument.clear();
    model.startBounce(false, QStringLiteral("opus"), 16, 96000, QStringLiteral("shaped"), false,
                      -16.0, QString());
    CHECK(sent_argument.find("file=opus") != std::string::npos);
    CHECK(sent_argument.find("bitrate=128") != std::string::npos);
    CHECK(api::parse_bounce_argument(sent_argument, sent, why));
    model.tick();
    model.tick();
    click(view, named(win, QStringLiteral("bounceDismiss")));
    // Stems take the same words: Ogg at 192 kb/s is not a BWF.
    pick(view, win, "bounceFileFormat", "bounceFile_ogg");
    pick(view, win, "bounceBitrate", "bounceKbps_192");
    CHECK(win->property("file").toString() == QStringLiteral("ogg") && win->property("kbps").toInt() == 192);
    sent_stems.clear();
    // The bitrate row just re-laid the window out: a press may be lost, so
    // repeat (bounded) until the engine saw the call.
    for (int attempt = 0; attempt < 5 && sent_stems.empty(); ++attempt) {
        click(view, named(win, QStringLiteral("stemsStart")));
        QCoreApplication::processEvents();
    }
    CHECK(!sent_stems.empty());
    CHECK(api::parse_stems_argument(sent_stems, stems, why));
    CHECK(stems.base.file == api::BounceFile::Ogg && stems.base.bitrate_kbps == 192);
    model.tick();
    model.tick();
    click(view, named(win, QStringLiteral("bounceDismiss")));

    QQuickItem* close = named(win, QStringLiteral("bounceClose"));
    click(view, close);
    if (session.bounceOpen() || win->isVisible()) {
        // Flaky on CI (not reproduced locally): say what the scene looked like.
        const QPointF centre = close->mapToScene(QPointF(close->width() / 2, close->height() / 2));
        std::fprintf(stderr,
                     "close click did not close: bounceOpen=%d winVisible=%d closeVisible=%d closeEnabled=%d "
                     "closeAt=%.1f,%.1f view=%dx%d bounceResult='%s' bounceRunning=%d\n",
                     int(session.bounceOpen()), int(win->isVisible()), int(close->isVisible()),
                     int(close->isEnabled()), centre.x(), centre.y(), view.width(), view.height(),
                     qPrintable(model.bounceResult()), int(model.bounceRunning()));
    }
    CHECK(!session.bounceOpen() && !win->isVisible());
    return 0;
}

// An engine that does not list the capability: no Stems section.
int stems_hidden_without_the_capability() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    cfg.capabilities = {api::kCapabilityBounce};
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));
    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(2, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.tick();
    CHECK(model.bounceAvailable() && !model.stemsAvailable());
    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    CHECK(view.status() == QQuickView::Ready);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    model.invoke(QStringLiteral("window.bounce"), -1);
    QQuickItem* win = named(view.rootObject(), QStringLiteral("bounceWindow"));
    CHECK(win != nullptr && win->isVisible());
    CHECK(!named(win, QStringLiteral("stemsStart"))->isVisible());
    CHECK(!named(win, QStringLiteral("stemsByTrack"))->isVisible());
    return 0;
}

bool inside(QQuickItem* item, QQuickItem* frame) {
    const QRectF r = item->mapRectToItem(frame, QRectF(0, 0, item->width(), item->height()));
    return r.top() >= 0 && r.bottom() <= frame->height() && r.left() >= 0 && r.right() <= frame->width();
}

// A window too short for every option: the options scroll, the actions stay
// on screen and take a click.
int actions_stay_in_reach_on_a_short_window() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    cfg.capabilities = {api::kCapabilityBounce, api::kCapabilityStems};
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));
    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(2, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    std::string sent;
    KeyRouter router(map, engine.info().implemented_commands,
                     [&](const std::string& c, const CommandContext& ctx) {
                         if (c == "mix.bounce") sent = ctx.argument;
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.tick();
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(1280, 600);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    CHECK(view.status() == QQuickView::Ready);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    model.invoke(QStringLiteral("window.bounce"), -1);
    QQuickItem* root = view.rootObject();
    QQuickItem* win = named(root, QStringLiteral("bounceWindow"));
    CHECK(win != nullptr && win->isVisible());
    QQuickItem* start = named(win, QStringLiteral("bounceStart"));
    CHECK(start != nullptr);
    settled_centre(view, start);
    CHECK(inside(win, root) && inside(start, win) && inside(start, root));
    CHECK(inside(named(win, QStringLiteral("bounceCancel")), win));
    QQuickItem* options = named(win, QStringLiteral("bounceOptions"));
    CHECK(options->property("contentHeight").toReal() > options->height());
    click(view, start);
    CHECK(!sent.empty());
    // The result and Dismiss arrive: still nothing pushed off.
    model.tick();
    model.tick();
    QQuickItem* dismiss = named(win, QStringLiteral("bounceDismiss"));
    settled_centre(view, dismiss);
    CHECK(inside(win, root) && inside(start, win) && inside(dismiss, win));
    click(view, dismiss);
    CHECK(model.bounceState() == -1);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    qInstallMessageHandler(count_qml_errors);
    if (bounce_window_over_the_fake_engine()) return 1;
    if (stems_hidden_without_the_capability()) return 1;
    if (actions_stay_in_reach_on_a_short_window()) return 1;
    if (g_qml_errors != 0) {
        std::fprintf(stderr, "QML raised %d ReferenceError/TypeError\n", g_qml_errors);
        return 1;
    }
    std::printf("ui bounce window: ok\n");
    return 0;
}
