// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click's strip (ADR-0355): ClickModel over the replica's settings.click
// and the three click commands, and the strip and Out chooser loaded offscreen.
//
//   - the model reads level, mute and output from the settings, and lists the
//     Master and the device's outputs and pairs, never an aux bus;
//   - each control sends exactly its command with its argument; a level the
//     strip cannot take is refused, held and not sent; an engine without the
//     commands gets no strip and a refusal;
//   - through FakeEngine the commands change the engine's document, outside
//     the undo history, and a route past the device reads as missing;
//   - the QML: the strip is open while the click is on and a narrow tab
//     otherwise, M and Out act, the chooser lists and picks, and Main carries it.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "click_strip_model.h"
#include "control_adapter.h"
#include "key_router.h"
#include "register_types.h"
#include "replica_document.h"
#include "peak_source.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/model/click_bus.h"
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

// A model with no engine: what it sends is recorded, its document is a local
// ClickBus, its device has four outputs.
struct Bench {
    model::ClickBus bus;
    std::vector<std::pair<QString, QString>> sent;
    std::vector<QString> refusals;
    bool implemented = true;
    int outputs = 4;
    ClickModel click{ClickModel::Hooks{
        [this](const QString& c, const QString& a) { sent.emplace_back(c, a); return true; },
        [this](const QString&) { return implemented; },
        [this]() -> const model::ClickBus& { return bus; },
        [this]() { return DeviceOutputs{outputs, {}}; },
        [this](const QString& why) { refusals.push_back(why); }}};
    bool last_is(const char* command, const char* argument) const {
        return !sent.empty() && sent.back().first == QLatin1String(command) &&
               sent.back().second == QLatin1String(argument);
    }
};

int reads_settings_and_lists_outputs() {
    Bench b;
    CHECK(b.click.available());
    CHECK(b.click.gainDb() == 0.0 && b.click.gainText() == QStringLiteral("0.0"));
    CHECK(!b.click.muted() && b.click.onMaster());
    CHECK(b.click.outputLabel() == QStringLiteral("Master") && !b.click.outputMissing());
    // The Master, every output, every pair: no aux bus, nothing past the device.
    const QVariantList list = b.click.choices();
    const char* want[] = {"Master", "Out 1", "Out 2", "Out 3", "Out 4", "Out 1-2", "Out 3-4"};
    CHECK(list.size() == 7);
    for (int i = 0; i < 7; ++i) {
        CHECK(list[i].toMap()[QStringLiteral("label")].toString() == QLatin1String(want[i]));
    }
    CHECK(list[0].toMap()[QStringLiteral("current")].toBool());
    CHECK(!list[1].toMap()[QStringLiteral("current")].toBool());

    b.bus.gain_db = -12.5f;
    b.bus.mute = true;
    b.bus.hardware = 2;
    b.bus.hardware_width = 1;
    b.click.refresh();
    CHECK(b.click.gainText() == QStringLiteral("-12.5") && b.click.muted() && !b.click.onMaster());
    CHECK(b.click.outputLabel() == QStringLiteral("Out 3"));
    CHECK(b.click.choices()[3].toMap()[QStringLiteral("current")].toBool());
    b.bus.hardware = 2;
    b.bus.hardware_width = 2;
    CHECK(b.click.outputLabel() == QStringLiteral("Out 3-4"));
    CHECK(b.click.choices()[6].toMap()[QStringLiteral("current")].toBool());

    b.bus.gain_db = model::kClickSilentDb;
    CHECK(b.click.gainText() == QStringLiteral("-inf"));
    b.outputs = 0;   // the engine has not said: only the Master is offered
    CHECK(b.click.choices().size() == 1);
    std::printf("  reads settings and lists outputs: ok\n");
    return 0;
}

int sends_the_three_commands() {
    Bench b;
    CHECK(b.click.setLevelText(QStringLiteral("-12")));
    CHECK(b.last_is("click.set_level", "-12.00"));
    CHECK(b.click.setLevelText(QStringLiteral("-inf")));
    CHECK(b.last_is("click.set_level", "-inf"));
    CHECK(b.click.setLevelText(QStringLiteral("+6 dB")));
    CHECK(b.last_is("click.set_level", "6.00"));
    b.click.resetLevel();
    CHECK(b.last_is("click.set_level", "0.00"));
    b.click.toggleMute();
    CHECK(b.last_is("click.toggle_mute", ""));
    CHECK(b.click.chooseItem(0));
    CHECK(b.last_is("click.set_output", "master"));
    CHECK(b.click.chooseItem(3));   // Out 3, alone
    CHECK(b.last_is("click.set_output", "2 mono"));
    CHECK(b.click.chooseItem(6));   // Out 3-4
    CHECK(b.last_is("click.set_output", "2"));
    const size_t n = b.sent.size();
    CHECK(!b.click.chooseItem(7) && !b.click.chooseItem(-1) && b.sent.size() == n);

    // A level the strip cannot take is refused where the operator sees it and
    // never sent: above +6 dB, and what is not a number.
    CHECK(!b.click.setLevelText(QStringLiteral("+7")));
    CHECK(!b.click.setLevelText(QStringLiteral("loud")));
    CHECK(b.sent.size() == n && b.refusals.size() == 2);
    CHECK(b.refusals[0].contains(QStringLiteral("+6")));
    std::printf("  sends the three commands: ok\n");
    return 0;
}

int fader_drag_rides_and_clamps() {
    Bench b;
    b.click.beginRide();
    b.click.faderDrag(-1000, 100, false);   // far up: the top is +6 dB
    CHECK(b.last_is("click.set_level", "6.00") && b.click.gainDb() == 6.0);
    b.click.faderDrag(-50, 100, false);     // nothing above the top
    CHECK(b.click.gainDb() == 6.0);
    const size_t n = b.sent.size();
    b.click.faderDrag(10, 100, true);       // a fine step down
    CHECK(b.sent.size() == n + 1 && b.click.gainDb() < 6.0 && b.click.gainDb() > 0.0);
    b.click.faderDrag(1000, 100, false);    // far down: -inf
    CHECK(b.last_is("click.set_level", "-inf") && b.click.gainText() == QStringLiteral("-inf"));
    b.click.endRide();
    // Released, the shown value is the document's again.
    CHECK(b.click.gainDb() == 0.0);
    CHECK(b.click.position(6.0) == 1.0 && b.click.position(-144.0) == 0.0);
    CHECK(b.click.position(0.0) > 0.0 && b.click.position(0.0) < 1.0);
    std::printf("  fader drag rides and clamps: ok\n");
    return 0;
}

int an_engine_without_the_commands_gets_no_strip() {
    Bench b;
    b.implemented = false;
    CHECK(!b.click.available());
    b.click.toggleMute();
    CHECK(b.sent.empty() && b.refusals.size() == 1);
    CHECK(b.refusals[0].contains(QStringLiteral("click.toggle_mute")));
    std::printf("  no commands, no strip: ok\n");
    return 0;
}

// The engine behind it, wired as main() wires it.
struct Rig {
    api::testing::FakeEngine fake{config()};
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
    int outputs = 4;
    int changes = 0;
    std::vector<QString> refusals;
    ClickModel click{ClickModel::Hooks{
        [this](const QString& c, const QString& a) { shell.invokeWith(c, -1, a); return true; },
        [this](const QString& c) { return shell.implemented(c); },
        [this]() -> const model::ClickBus& { return doc.snapshot().settings.click; },
        [this]() { return DeviceOutputs{outputs, {}}; },
        [this](const QString& why) { refusals.push_back(why); }}};

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 2;
        return c;
    }
    Rig() {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        QObject::connect(&session, &SessionModel::mixChanged, &click, &ClickModel::refresh);
        QObject::connect(&click, &ClickModel::changed, [this]() { ++changes; });
        session.installCommands(router.local());
        router.prepare({});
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
    const model::ClickBus& engine_click() { return fake.document().settings.click; }
};

int the_commands_reach_the_engine() {
    Rig r;
    CHECK(r.connect());
    CHECK(r.click.available());
    CHECK(r.engine_click().is_default());
    const std::string undo_before = r.doc.undo_label();

    CHECK(r.click.setLevelText(QStringLiteral("-12")));
    r.settle();
    CHECK(r.engine_click().gain_db == -12.0f);
    CHECK(r.click.gainDb() == -12.0 && r.click.gainText() == QStringLiteral("-12.0"));

    r.click.toggleMute();
    r.settle();
    CHECK(r.engine_click().mute && r.click.muted());

    CHECK(r.click.chooseItem(6));   // Out 3-4
    r.settle();
    CHECK(r.engine_click().hardware == 2 && r.engine_click().hardware_width == 2);
    CHECK(r.click.outputLabel() == QStringLiteral("Out 3-4") && !r.click.outputMissing());
    CHECK(r.click.chooseItem(1));   // Out 1, alone
    r.settle();
    CHECK(r.engine_click().hardware == 0 && r.engine_click().hardware_width == 1);

    CHECK(r.click.chooseItem(0));
    r.settle();
    CHECK(r.engine_click().hardware == model::kClickOnMaster && r.click.onMaster());
    CHECK(r.changes > 0);
    // Mix state: no edit-undo step.
    CHECK(r.doc.undo_label() == undo_before);

    // A route the device lacks (a pair the engine's limits allow) reads as
    // missing, with the notice, and no entry of the chooser is current.
    r.shell.invokeWith(QStringLiteral("click.set_output"), -1, QStringLiteral("6"));
    r.settle();
    CHECK(r.engine_click().hardware == 6);
    CHECK(r.click.outputMissing() && r.click.outputLabel() == QStringLiteral("Out 7-8 (missing)"));
    CHECK(r.click.outputNotice().contains(QStringLiteral("plays nowhere")));
    for (const QVariant& v : r.click.choices()) CHECK(!v.toMap()[QStringLiteral("current")].toBool());

    // The engine's own refusal of a bad argument leaves the strip as it was.
    r.shell.invokeWith(QStringLiteral("click.set_level"), -1, QStringLiteral("+9"));
    r.settle();
    CHECK(r.engine_click().gain_db == -12.0f);
    std::printf("  the commands reach the engine: ok\n");
    return 0;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QPoint centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

int strip_qml() {
    Rig r;
    CHECK(r.connect());
    QQuickView view;
    view.resize(400, 640);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("click"), QVariant::fromValue(&r.click)},
                               {QStringLiteral("clickOn"), false}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/ClickStrip.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    QQuickItem* strip = view.rootObject();
    strip->setHeight(600);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));

    // Click off: a narrow tab that says so, and no controls.
    CHECK(strip->width() < 40);
    CHECK(named(strip, QStringLiteral("clickCollapsed"))->isVisible());
    CHECK(!named(strip, QStringLiteral("clickBody"))->isVisible());

    // Click on: the strip, as wide as a strip is.
    strip->setProperty("clickOn", true);
    QTest::qWait(30);
    CHECK(strip->width() == strip->property("openWidth").toInt());
    CHECK(named(strip, QStringLiteral("clickBody"))->isVisible());
    CHECK(!named(strip, QStringLiteral("clickCollapsed"))->isVisible());
    CHECK(named(strip, QStringLiteral("clickOutput"))->property("text").toString() ==
          QStringLiteral("Master"));

    // M mutes the click through its command.
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(named(strip, QStringLiteral("clickMute"))));
    r.settle();
    QTest::qWait(30);
    CHECK(r.engine_click().mute);
    CHECK(named(strip, QStringLiteral("clickMute"))->property("active").toBool());

    // A double-click on the fader is 0 dB.
    CHECK(r.click.setLevelText(QStringLiteral("-20")));
    r.settle();
    CHECK(r.engine_click().gain_db == -20.0f);
    QQuickItem* fader = named(strip, QStringLiteral("clickFader"));
    QTest::mouseDClick(&view, Qt::LeftButton, {}, centre(fader));
    r.settle();
    QTest::qWait(30);
    CHECK(r.engine_click().gain_db == 0.0f);

    // Out opens the chooser; the chooser lists the Master and the outputs.
    CHECK(!r.click.chooserOpen());
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(named(strip, QStringLiteral("clickOutput"))));
    CHECK(r.click.chooserOpen());
    std::printf("  strip QML: ok\n");
    return 0;
}

int chooser_qml() {
    Bench b;
    QQuickView view;
    view.resize(500, 500);
    view.setInitialProperties({{QStringLiteral("click"), QVariant::fromValue(&b.click)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/ClickChooser.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    QQuickItem* root = view.rootObject();
    root->setSize(QSizeF(500, 500));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    CHECK(named(root, QStringLiteral("clickChoice6")) != nullptr);
    CHECK(named(root, QStringLiteral("clickChoice7")) == nullptr);
    b.click.openChooser();
    QQuickItem* pick = named(root, QStringLiteral("clickChoice3"));
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(pick));
    QTest::qWait(30);
    CHECK(b.last_is("click.set_output", "2 mono"));
    CHECK(!b.click.chooserOpen());
    std::printf("  chooser QML: ok\n");
    return 0;
}

// The Mix window in Main: the strip beside the Master is the tab while the
// transport's click is off (this rig has no transport model), and the chooser
// is not shown until asked.
int main_qml() {
    Rig r;
    CHECK(r.connect());
    QQuickView view;
    view.resize(1280, 800);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("clickModel"), QVariant::fromValue(&r.click)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.shell.routeKeysFrom(&view);
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();
    QQuickItem* strip = named(root, QStringLiteral("clickStrip"));
    CHECK(strip != nullptr && strip->isVisible());
    CHECK(named(strip, QStringLiteral("clickCollapsed"))->isVisible());
    CHECK(named(root, QStringLiteral("clickChooserPanel")) == nullptr ||
          !named(root, QStringLiteral("clickChooserPanel"))->isVisible());
    r.click.openChooser();
    QTest::qWait(30);
    QQuickItem* panel = named(root, QStringLiteral("clickChooserPanel"));
    CHECK(panel != nullptr && panel->isVisible());
    r.click.closeChooser();
    std::printf("  Main QML: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (reads_settings_and_lists_outputs() != 0) return 1;
    if (sends_the_three_commands() != 0) return 1;
    if (fader_drag_rides_and_clamps() != 0) return 1;
    if (an_engine_without_the_commands_gets_no_strip() != 0) return 1;
    if (the_commands_reach_the_engine() != 0) return 1;
    if (strip_qml() != 0) return 1;
    if (chooser_qml() != 0) return 1;
    if (main_qml() != 0) return 1;
    std::printf("ui click strip: all checks passed\n");
    return 0;
}
