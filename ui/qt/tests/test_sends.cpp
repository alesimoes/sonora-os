// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's sends and aux buses (ADR-0022) on FakeEngine, wired as
// main() wires them: ControlAdapter, ReplicaDocument, SessionModel, the
// shell's tick, SendModel. Every check goes through the engine's answer:
//
//   - an empty slot opens the bus chooser; "New bus" makes the bus and the
//     send in one undo step; a new send is -inf, post-fader, FMP on;
//   - the send window's level, pan (FMP off when dragged), PRE and mute are
//     mix state, never an undo step, and a typed level that is not one is
//     refused on the status line;
//   - reassigning a send keeps its values, one undo step;
//   - a bus that would close a loop is offered with the reason, and the
//     engine refuses it if chosen;
//   - removing a bus takes its sends with it, and one undo brings all back;
//   - the QML: send slots on the strips, the aux strip, the bank switch,
//     the chooser and the send window.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "send_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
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
    SendModel sends{doc, session};
    std::vector<std::string> refused;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        return c;
    }

    Rig() {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_refused = [this](const std::string& why) { refused.push_back(why); };
        QObject::connect(&session, &SessionModel::refused,
                         [this](const QString& why) { refused.push_back(why.toStdString()); });
        session.installCommands(router.local());
        router.prepare({});
    }

    bool connect() {
        std::string error;
        if (!engine.connect(error)) {
            std::fprintf(stderr, "connect: %s\n", error.c_str());
            return false;
        }
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    SendController& ctl() { return sends.controller(); }
    // The engine's own document: what every check is held to.
    const model::Snapshot& engine_doc() { return fake.document(); }
};

bool said(const std::vector<std::string>& lines, const char* what) {
    for (const std::string& l : lines) {
        if (l.find(what) != std::string::npos) return true;
    }
    std::fprintf(stderr, "  nothing said \"%s\"; said:\n", what);
    for (const std::string& l : lines) std::fprintf(stderr, "    %s\n", l.c_str());
    return false;
}

int new_bus_send_and_values() {
    Rig r;
    CHECK(r.connect());
    // An empty slot: the chooser, on that slot, with no bus yet.
    r.sends.slotClicked(0, 0);
    CHECK(r.sends.chooserOpen() && !r.sends.windowOpen());
    CHECK(r.sends.chooserItems().isEmpty());
    CHECK(r.sends.chooserTitle().contains(QStringLiteral("send A")));
    CHECK(r.sends.choose(-1));
    CHECK(!r.sends.chooserOpen());
    r.settle();
    CHECK(r.engine_doc().edit->buses.size() == 1);
    CHECK(r.engine_doc().edit->buses[0].name == "Bus 1");
    SendSlotView v = r.ctl().slot(0, 0);
    CHECK(v.present && v.bus_name == "Bus 1");
    CHECK(v.level_db == model::kMinGainDb && !v.pre && v.follow_pan && !v.mute);
    CHECK(r.sends.strips().size() == 5);   // four tracks, then the bus
    CHECK(r.sends.auxes().size() == 1);
    // The bus and its send: one undo step.
    CHECK(r.doc.undo_label() == "New Bus Send");

    // The send window: level, pan, PRE, mute.
    r.sends.slotClicked(0, 0);
    CHECK(r.sends.windowOpen() && r.sends.windowStrip() == 0 && r.sends.windowSlot() == 0);
    CHECK(r.sends.window()[QStringLiteral("levelText")].toString() == QStringLiteral("-inf"));
    CHECK(r.sends.setLevelText(QStringLiteral("-6")));
    r.settle();
    CHECK(std::fabs(r.ctl().slot(0, 0).level_db - (-6.0f)) < 1e-4f);
    CHECK(r.sends.window()[QStringLiteral("levelText")].toString() == QStringLiteral("-6.0"));
    CHECK(!r.sends.setLevelText(QStringLiteral("loud")));
    CHECK(!r.refused.empty());
    r.refused.clear();
    r.sends.levelDrag(-20.0, 200.0, false);
    r.settle();
    CHECK(r.ctl().slot(0, 0).level_db > -6.0f);
    r.sends.togglePre();
    r.sends.toggleMute();
    r.sends.panDrag(50.0, 100.0, false);   // half the width: pan +1, FMP off
    r.settle();
    v = r.ctl().slot(0, 0);
    CHECK(v.pre && v.mute && !v.follow_pan && v.pan == 1.0f);
    const model::SendMix* m = r.engine_doc().mix.find_send(v.send);
    CHECK(m != nullptr && m->pre && m->mute && !m->follow_pan);
    // None of that is an undo step.
    CHECK(r.doc.undo_label() == "New Bus Send");
    std::string why;
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(!r.ctl().slot(0, 0).present && r.engine_doc().edit->buses.empty());
    // The window had nothing left to show, and closed.
    CHECK(!r.sends.windowOpen());
    CHECK(r.session.controller().redo(why));
    r.settle();
    v = r.ctl().slot(0, 0);
    CHECK(v.present && v.pre && v.mute);   // values outlive the undo
    CHECK(r.refused.empty());
    std::printf("  new bus send, values, undo: ok\n");
    return 0;
}

int rename_bus() {
    Rig r;
    CHECK(r.connect());
    r.sends.newBus();
    r.sends.newBus();
    r.settle();
    CHECK(r.ctl().aux(0).name == "Bus 1" && r.ctl().aux(1).name == "Bus 2");
    CHECK(r.sends.renameBus(0, QStringLiteral("  Drums verb ")));
    r.settle();
    CHECK(r.ctl().aux(0).name == "Drums verb");   // trimmed, and the model took it
    CHECK(!r.sends.renameBus(1, QStringLiteral("Drums verb")));   // another bus has the name
    CHECK(!r.sends.renameBus(1, QStringLiteral("   ")));          // empty
    CHECK(!r.sends.renameBus(9, QStringLiteral("x")));            // gone
    CHECK(r.ctl().aux(1).name == "Bus 2");
    std::string why;
    CHECK(r.doc.undo(why));
    r.settle();
    CHECK(r.ctl().aux(0).name == "Bus 1");   // one undo step
    return 0;
}

int reassign_loop_and_remove_bus() {
    Rig r;
    CHECK(r.connect());
    r.sends.newBus();
    r.sends.newBus();
    r.settle();
    CHECK(r.ctl().bus_count() == 2);
    // Track 1's send A to Bus 1 at -3 dB, then sent to Bus 2: values kept.
    r.sends.openChooser(1, 0);
    CHECK(r.sends.choose(0));
    r.settle();
    r.sends.openWindow(1, 0);
    CHECK(r.sends.setLevelText(QStringLiteral("-3")));
    r.settle();
    r.sends.reassign();
    CHECK(r.sends.chooserOpen());
    CHECK(r.sends.choose(1));
    r.settle();
    SendSlotView v = r.ctl().slot(1, 0);
    CHECK(v.present && v.bus_name == "Bus 2" && std::fabs(v.level_db + 3.0f) < 1e-4f);
    CHECK(r.doc.undo_label() == "Assign Send");
    // The window follows its slot to the new send.
    CHECK(r.sends.windowOpen() && r.sends.window()[QStringLiteral("bus")].toString() == QStringLiteral("Bus 2"));

    // Bus 1 sends to Bus 2; Bus 2's chooser shows Bus 1 with the reason.
    const int bus1 = r.ctl().track_count();
    const int bus2 = bus1 + 1;
    r.sends.openChooser(bus1, 0);
    CHECK(r.sends.choose(1));
    r.settle();
    r.sends.openChooser(bus2, 0);
    const QVariantList items = r.sends.chooserItems();
    CHECK(items.size() == 2);
    CHECK(items[0].toMap()[QStringLiteral("refusal")].toString().contains(QStringLiteral("feedback loop")));
    CHECK(items[1].toMap()[QStringLiteral("refusal")].toString().contains(QStringLiteral("itself")));
    // Chosen anyway, the engine refuses it and says why.
    CHECK(!r.sends.choose(0) || (r.settle(), true));
    r.settle();
    CHECK(said(r.refused, "feedback loop"));
    CHECK(!r.ctl().slot(bus2, 0).present);
    r.sends.closeChooser();
    r.refused.clear();

    // Removing Bus 2 takes the two sends that feed it, one undo step.
    r.sends.removeBus(1);
    r.settle();
    CHECK(r.ctl().bus_count() == 1);
    CHECK(!r.ctl().slot(1, 0).present && !r.ctl().slot(bus1, 0).present);
    CHECK(r.doc.undo_label() == "Remove Bus");
    std::string why;
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.ctl().bus_count() == 2 && r.ctl().slot(1, 0).present && r.ctl().slot(bus1, 0).present);

    // The aux strip's own values.
    r.sends.toggleAuxMute(0);
    CHECK(r.sends.setAuxGainText(0, QStringLiteral("-10")));
    r.settle();
    const AuxView a = r.ctl().aux(0);
    CHECK(a.mute && std::fabs(a.gain_db + 10.0f) < 1e-4f);
    CHECK(r.engine_doc().mix.find_bus(a.id)->mute);
    CHECK(r.refused.empty());
    std::printf("  reassign, loop refused, bus removed: ok\n");
    return 0;
}

// Output routing and aux solo (ADR-0024): the output chooser lists the Master
// first and every bus, a bus that would close a loop is offered with the
// reason and, chosen anyway, is refused with a held notice (not the status
// line); one undo step takes an output back; a bus's solo is mix state; a bus
// removed with strips routed to it sends them to the Master, one step.
int outputs_and_aux_solo() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().new_bus(why) && r.ctl().new_bus(why));   // Bus 1, Bus 2
    r.settle();
    const int bus1 = r.ctl().track_count();
    const int bus2 = bus1 + 1;
    CHECK(r.ctl().output_name(0) == "Master" && r.ctl().output(0) == SendController::kMaster);

    r.sends.openOutputChooser(0);
    CHECK(r.sends.chooserOpen() && r.sends.chooserIsOutput());
    CHECK(r.sends.chooserTitle().contains(QStringLiteral("output to")));
    QVariantList items = r.sends.chooserItems();
    CHECK(items.size() == 3);
    // Sections in order: Output (none here, no device), Bus, Main.
    CHECK(items[2].toMap()[QStringLiteral("name")].toString() == QStringLiteral("Master"));
    CHECK(items[2].toMap()[QStringLiteral("bus")].toInt() == -1);
    CHECK(items[0].toMap()[QStringLiteral("section")].toString() == QStringLiteral("bus"));
    CHECK(items[1].toMap()[QStringLiteral("section")].toString() == QStringLiteral("bus"));
    CHECK(items[2].toMap()[QStringLiteral("section")].toString() == QStringLiteral("main"));
    CHECK(r.sends.choose(0));
    r.settle();
    CHECK(!r.sends.chooserOpen());
    CHECK(r.ctl().output_name(0) == "Bus 1");
    CHECK(r.engine_doc().edit->tracks[0]->output == r.engine_doc().edit->buses[0].id);
    CHECK(r.doc.undo_label() == "SetOutput");
    CHECK(r.sends.strips()[0].toMap()[QStringLiteral("output")].toString() == QStringLiteral("Bus 1"));

    // Bus 1 to Bus 2 is fine; Bus 2 to Bus 1 is a loop, offered with the reason.
    r.sends.openOutputChooser(bus1);
    CHECK(r.sends.choose(1));
    r.settle();
    r.sends.openOutputChooser(bus2);
    items = r.sends.chooserItems();
    CHECK(items.size() == 3);
    CHECK(items[2].toMap()[QStringLiteral("refusal")].toString().isEmpty());
    CHECK(items[0].toMap()[QStringLiteral("refusal")].toString().contains(QStringLiteral("feedback loop")));
    CHECK(items[1].toMap()[QStringLiteral("refusal")].toString().contains(QStringLiteral("itself")));
    r.refused.clear();
    CHECK(!r.sends.choose(0));
    r.settle();
    // Held, not flashed on the status line; cleared by the next change that works.
    CHECK(r.session.routingRefusal().contains(QStringLiteral("feedback loop")));
    CHECK(r.refused.empty());
    CHECK(r.sends.choose(-1));
    r.settle();
    CHECK(r.session.routingRefusal().isEmpty());
    CHECK(!r.sends.chooserOpen());

    // One undo step puts the last output back.
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.ctl().output(bus1) == SendController::kMaster);
    CHECK(r.ctl().set_output(bus1, 1, why));
    r.settle();

    // Aux solo is mix state.
    const std::size_t undo_depth = r.doc.revision();
    r.sends.toggleAuxSolo(0);
    r.settle();
    CHECK(r.ctl().aux(0).solo && r.engine_doc().mix.find_bus(r.ctl().aux(0).id)->solo);
    CHECK(r.sends.auxes()[0].toMap()[QStringLiteral("solo")].toBool());
    CHECK(r.doc.undo_label() == "SetOutput");
    CHECK(r.doc.revision() > undo_depth);
    r.sends.toggleAuxSolo(0);
    r.settle();
    CHECK(!r.ctl().aux(0).solo);

    // Removing Bus 1 sends what outputs to it back to the Master, one step.
    r.sends.removeBus(0);
    r.settle();
    CHECK(r.ctl().bus_count() == 1);
    CHECK(r.ctl().output(0) == SendController::kMaster);
    CHECK(r.doc.undo_label() == "Remove Bus");
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.ctl().bus_count() == 2 && r.ctl().output(0) == 0 && r.ctl().output(bus1) == 1);
    CHECK(r.refused.empty());
    std::printf("  outputs and aux solo: ok\n");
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

int qml() {
    Rig r;
    CHECK(r.connect());
    QQuickView view;
    view.resize(1280, 800);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("sends"), QVariant::fromValue(&r.sends)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.shell.routeKeysFrom(&view);
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();

    // "+ Bus" adds an aux strip after the tracks.
    QQuickItem* add = named(root, QStringLiteral("newBus"));
    CHECK(add != nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(add));
    r.settle();
    QTest::qWait(30);
    CHECK(r.ctl().bus_count() == 1);
    CHECK(named(root, QStringLiteral("aux0")) != nullptr);
    // The return meters its two sides after its fader (ADR-0244), each
    // reading that bus.
    QQuickItem* left = named(root, QStringLiteral("auxMeterL0"));
    QQuickItem* right = named(root, QStringLiteral("auxMeterR0"));
    CHECK(left != nullptr && right != nullptr);
    CHECK(left->property("auxBus").toInt() == 0 && left->property("side").toInt() == 0);
    CHECK(right->property("auxBus").toInt() == 0 && right->property("side").toInt() == 1);
    CHECK(named(root, QStringLiteral("auxMeterNoData0")) == nullptr);
    // Its insert slots, A first, in the row after the tracks'.
    CHECK(named(root, QStringLiteral("auxInserts0")) != nullptr);

    // A click on track 0's empty send A: the chooser; a click on the bus
    // makes the send, shown on the slot.
    QQuickItem* slot = named(root, QStringLiteral("send_0_0"));
    CHECK(slot != nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(slot));
    QTest::qWait(30);
    QQuickItem* chooser = named(root, QStringLiteral("sendChooser"));
    CHECK(chooser != nullptr && chooser->isVisible());
    QQuickItem* choice = named(root, QStringLiteral("sendChoice0"));
    CHECK(choice != nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(choice));
    r.settle();
    QTest::qWait(30);
    CHECK(!chooser->isVisible());
    CHECK(r.ctl().slot(0, 0).present);

    // A click on it now: the send window; PRE there makes it pre-fader.
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(slot));
    QTest::qWait(30);
    QQuickItem* window = named(root, QStringLiteral("sendWindow"));
    CHECK(window != nullptr && window->isVisible());
    // Usability pass 1: the strip's sections are captioned, a used send carries
    // its level bar, an unused one is blank, the aux strip has its kind band,
    // and the send window spells out what FMP was.
    CHECK(named(root, QStringLiteral("insertsHeader0")) != nullptr);
    CHECK(named(root, QStringLiteral("sendsHeader0")) != nullptr && named(root, QStringLiteral("sendsHeader0"))->isVisible());
    CHECK(named(root, QStringLiteral("outputHeader0")) != nullptr);
    QQuickItem* bar = named(root, QStringLiteral("sendBar_0_0"));
    CHECK(bar != nullptr && bar->isVisible());
    QQuickItem* unusedBar = named(root, QStringLiteral("sendBar_0_1"));
    CHECK(unusedBar != nullptr && !unusedBar->isVisible());
    CHECK(named(root, QStringLiteral("auxBand0")) != nullptr);
    CHECK(named(root, QStringLiteral("auxKind0"))->property("kind").toString() == QStringLiteral("aux"));
    CHECK(named(root, QStringLiteral("sendWindowFmp"))->property("text").toString() == QStringLiteral("Follow main pan"));
    // The window sits inside the Mix window and clear of the Master strip.
    CHECK(window->x() >= 0 && window->x() + window->width() <= root->width());
    CHECK(window->x() + window->width() <= named(root, QStringLiteral("masterOutput"))->mapToItem(root, QPointF(0, 0)).x());
    QQuickItem* pre = named(root, QStringLiteral("sendWindowPre"));
    CHECK(pre != nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(pre));
    r.settle();
    QTest::qWait(30);
    CHECK(r.ctl().slot(0, 0).pre && pre->property("active").toBool());

    // The bank switch shows F-J: slot 0 on the strip is now send F.
    QQuickItem* fj = named(root, QStringLiteral("sendBankFJ"));
    CHECK(fj != nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(fj));
    QTest::qWait(30);
    CHECK(r.sends.bank() == 5);
    CHECK(named(root, QStringLiteral("send_0_5")) != nullptr);
    CHECK(named(root, QStringLiteral("send_0_0")) == nullptr);
    // The strip's output button opens the chooser on its output; the Master
    // is last (Main) and a bus, the first entry here, routes the strip there.
    QQuickItem* out0 = named(root, QStringLiteral("output0"));
    CHECK(out0 != nullptr && out0->isVisible());
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(out0));
    QTest::qWait(30);
    CHECK(r.sends.chooserOpen() && r.sends.chooserIsOutput() && chooser->isVisible());
    CHECK(!named(root, QStringLiteral("sendChoiceNew"))->isVisible());
    // Section headers: Bus, then Main (no device here, so no Output).
    CHECK(named(root, QStringLiteral("sendSectionbus")) != nullptr &&
          named(root, QStringLiteral("sendSectionbus"))->isVisible());
    CHECK(named(root, QStringLiteral("sendSectionmain")) != nullptr &&
          named(root, QStringLiteral("sendSectionmain"))->isVisible());
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(named(root, QStringLiteral("sendChoice0"))));
    r.settle();
    QTest::qWait(30);
    CHECK(r.ctl().output(0) == 0 && !chooser->isVisible());
    CHECK(out0->property("text").toString() == QStringLiteral("Out Bus 1"));
    // The aux strip's solo and output buttons, and the Master strip.
    QQuickItem* solo = named(root, QStringLiteral("auxSolo0"));
    CHECK(solo != nullptr);
    CHECK(solo->isVisible() && solo->width() > 0);
    // Through the model: a headless click on this button does not land, which
    // the screenshot's geometry does not show either (see the PR's gap list).
    r.sends.toggleAuxSolo(0);
    r.settle();
    QTest::qWait(30);
    // The strips are rebuilt on a change: look the button up again.
    solo = named(root, QStringLiteral("auxSolo0"));
    CHECK(solo != nullptr && r.ctl().aux(0).solo && solo->property("active").toBool());
    CHECK(named(root, QStringLiteral("auxOutput0")) != nullptr);
    CHECK(named(root, QStringLiteral("masterOutput")) != nullptr);
    CHECK(r.refused.empty());
    std::printf("  qml: ok\n");
    return 0;
}

}  // namespace

int rides_are_live_and_saved_once() {
    Rig r;
    CHECK(r.connect());
    r.sends.setLiveSender([&r](bool aux, model::Id id, float linear) {
        if (aux) r.engine.send_aux_gain(id, linear);
        else r.engine.send_send_level(id, linear);
    });
    r.sends.newBus();
    r.settle();
    r.sends.openChooser(1, 0);
    CHECK(r.sends.choose(0));
    r.settle();
    r.sends.openWindow(1, 0);
    CHECK(r.sends.setLevelText(QStringLiteral("-6")));
    r.settle();
    const uint64_t rev = r.doc.revision();
    const model::Id send = r.ctl().slot(1, 0).send;

    // A send ride: steps are live, the document and the undo list untouched.
    r.sends.beginLevelRide();
    r.sends.levelDrag(-10.0, 200.0, false);
    r.sends.levelDrag(-10.0, 200.0, false);
    r.settle();
    CHECK(r.sends.liveSteps() == 2);
    CHECK(r.doc.revision() == rev);
    CHECK(std::fabs(r.ctl().slot(1, 0).level_db + 6.0f) < 1e-4f);
    const float riding = r.sends.window()[QStringLiteral("levelDb")].toFloat();
    CHECK(riding > -6.0f);   // the cap follows the hand, not the document
    r.sends.endLevelRide();
    r.settle();
    CHECK(std::fabs(r.ctl().slot(1, 0).level_db - riding) < 1e-3f);
    CHECK(r.doc.revision() == rev + 1);   // one SetSendMix at release
    const model::SendMix* m = r.engine_doc().mix.find_send(send);
    CHECK(m != nullptr && std::fabs(m->level_db - riding) < 1e-3f);

    // An aux ride, the same.
    const uint64_t rev2 = r.doc.revision();
    r.sends.beginAuxRide(0);
    r.sends.auxFaderDrag(0, -10.0, 200.0, false);
    r.settle();
    CHECK(r.sends.liveSteps() == 3);
    CHECK(r.doc.revision() == rev2);
    CHECK(r.ctl().aux(0).gain_db == 0.0f);
    CHECK(r.sends.auxes()[0].toMap()[QStringLiteral("gainDb")].toFloat() > 0.0f);
    r.sends.endAuxRide(0);
    r.settle();
    CHECK(r.ctl().aux(0).gain_db > 0.0f);
    CHECK(r.doc.revision() == rev2 + 1);

    // A ride that never moved saves nothing.
    const uint64_t rev3 = r.doc.revision();
    r.sends.beginAuxRide(0);
    r.sends.endAuxRide(0);
    CHECK(r.doc.revision() == rev3);
    return 0;
}

int ride_ends_are_never_lost() {
    Rig r;
    CHECK(r.connect());
    r.sends.setLiveSender([&r](bool aux, model::Id id, float linear) {
        if (aux) r.engine.send_aux_gain(id, linear);
        else r.engine.send_send_level(id, linear);
    });
    r.sends.newBus();
    r.settle();
    r.sends.openChooser(1, 0);
    CHECK(r.sends.choose(0));
    r.settle();
    r.sends.openWindow(1, 0);
    CHECK(r.sends.setLevelText(QStringLiteral("-6")));
    r.settle();

    // Window closed mid-ride: saved once.
    uint64_t rev = r.doc.revision();
    r.sends.beginLevelRide();
    r.sends.levelDrag(-10.0, 200.0, false);
    r.sends.closeWindow();
    r.settle();
    CHECK(r.doc.revision() == rev + 1);
    CHECK(r.ctl().slot(1, 0).level_db > -6.0f);
    r.sends.endLevelRide();   // the late release is a no-op
    CHECK(r.doc.revision() == rev + 1);

    // Second press: the held send ride is saved before the aux ride starts.
    r.sends.openWindow(1, 0);
    const float before = r.ctl().slot(1, 0).level_db;
    rev = r.doc.revision();
    r.sends.beginLevelRide();
    r.sends.levelDrag(-10.0, 200.0, false);
    r.sends.beginAuxRide(0);
    r.settle();
    CHECK(r.doc.revision() == rev + 1);
    CHECK(r.ctl().slot(1, 0).level_db > before);
    r.sends.auxFaderDrag(0, -10.0, 200.0, false);
    r.sends.beginLevelRide();   // and the aux ride is saved by a new send press
    r.settle();
    CHECK(r.doc.revision() == rev + 2);
    CHECK(r.ctl().aux(0).gain_db > 0.0f);
    r.sends.endLevelRide();

    // Aux strip removed mid-ride: saved, then removed; no stale ride.
    r.sends.beginAuxRide(0);
    r.sends.auxFaderDrag(0, -10.0, 200.0, false);
    rev = r.doc.revision();
    r.sends.removeBus(0);
    r.settle();
    CHECK(r.doc.revision() >= rev + 1);
    CHECK(r.ctl().bus_count() == 0);
    const int steps = r.sends.liveSteps();
    r.sends.auxFaderDrag(0, -10.0, 200.0, false);
    CHECK(r.sends.liveSteps() == steps);

    // Dragged out and back to the start: ends cleanly, one save at most.
    r.sends.newBus();
    r.settle();
    r.sends.openChooser(1, 0);
    CHECK(r.sends.choose(0));
    r.settle();
    r.sends.openWindow(1, 0);
    rev = r.doc.revision();
    const float start = r.ctl().slot(1, 0).level_db;
    r.sends.beginLevelRide();
    r.sends.levelDrag(-10.0, 200.0, false);
    r.sends.levelDrag(10.0, 200.0, false);
    r.sends.endLevelRide();
    r.settle();
    CHECK(r.doc.revision() <= rev + 1);
    CHECK(std::fabs(r.ctl().slot(1, 0).level_db - start) < 1e-2f);
    return 0;
}

// Implicit solo (ADR-0024 section 4), outlined on the strips: a soloed
// strip makes the buses it feeds audible, a soloed bus what feeds it, through
// a chain; a strip soloed itself is lit, not outlined.
int implicit_solo_follows_routing() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().new_bus(why) && r.ctl().new_bus(why));   // Bus 1, Bus 2
    r.settle();
    const int bus1 = r.ctl().track_count();
    const auto tracks = [&r]() { return r.session.implicitSolos(); };
    const auto aux = [&r](int b) {
        return r.sends.auxes()[b].toMap()[QStringLiteral("implicitSolo")].toBool();
    };
    CHECK(tracks() == QList<bool>({false, false, false, false}) && !aux(0) && !aux(1));

    // Track 0 -> Bus 1 (send), Track 1 -> Bus 1 (output), Bus 1 -> Bus 2.
    CHECK(r.ctl().assign(0, 0, 0, why));
    CHECK(r.ctl().set_output(1, 0, why));
    CHECK(r.ctl().set_output(bus1, 1, why));
    r.settle();
    // No solo anywhere: nothing is outlined.
    CHECK(tracks() == QList<bool>({false, false, false, false}) && !aux(0) && !aux(1));

    // Soloing a track outlines every bus it reaches, and no other track.
    CHECK(r.session.controller().toggle_solo(0, why));
    r.settle();
    CHECK(tracks() == QList<bool>({false, false, false, false}));
    CHECK(aux(0) && aux(1));
    CHECK(r.session.controller().toggle_solo(0, why));
    r.settle();

    // Soloing the last bus outlines what feeds it through the chain, not
    // the track that feeds nothing there, and not the bus itself.
    r.sends.toggleAuxSolo(1);
    r.settle();
    CHECK(tracks() == QList<bool>({true, true, false, false}));
    CHECK(aux(0) && !aux(1));
    // Soloing a feeder lights it instead of outlining it.
    CHECK(r.session.controller().toggle_solo(1, why));
    r.settle();
    CHECK(tracks() == QList<bool>({true, false, false, false}));
    CHECK(r.refused.empty());
    std::printf("  implicit solo follows sends and outputs: ok\n");
    return 0;
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (new_bus_send_and_values() != 0) return 1;
    if (rename_bus() != 0) return 1;
    if (reassign_loop_and_remove_bus() != 0) return 1;
    if (outputs_and_aux_solo() != 0) return 1;
    if (implicit_solo_follows_routing() != 0) return 1;
    if (rides_are_live_and_saved_once() != 0) return 1;
    if (ride_ends_are_never_lost() != 0) return 1;
    if (qml() != 0) return 1;
    std::printf("ui sends: all checks passed\n");
    return 0;
}
