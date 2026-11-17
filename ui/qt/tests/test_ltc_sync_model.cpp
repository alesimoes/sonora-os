// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync window's model (ADR-0124 amendment of 2026-11-15): the picks
// follow the engine's LtcSync event and go out as the canonical
// sync.ltc.set argument; the status, its lamp and the timecode are the
// engine's; a refusal is held until the next accepted change; an engine
// without sync refuses before sending; ControlAdapter carries the fake
// engine's events to it; and SyncWindow.qml loads against it.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QVariantMap>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "ltc_sync_model.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"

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

api::EngineEvent event(api::LtcSyncMode mode, uint32_t port, api::LtcSyncStatus status,
                       const std::string& reason = {}) {
    api::LtcSyncReport r;
    r.settings.mode = mode;
    if (mode == api::LtcSyncMode::Chase) r.settings.input = port;
    if (mode == api::LtcSyncMode::Generate) r.settings.output = port;
    r.status = status;
    r.reason = reason;
    return api::ltc_sync_event(r);
}

struct Rig {
    LtcSyncModel model;
    std::vector<std::string> sent;
    Rig() {
        model.set_engine(true, 18, 20);
        model.set_sender([this](const std::string& argument) {
            sent.push_back(argument);
            return uint64_t{sent.size()};
        });
    }
};

void picks_follow_the_engine_and_apply() {
    Rig r;
    // Before the engine says anything: a chase would read the last input,
    // a generator the first output past the monitor pair.
    CHECK(r.model.status() == "not reported yet");
    CHECK(r.model.input() == 18 && r.model.output() == 3);
    r.model.on_event(event(api::LtcSyncMode::Off, 0, api::LtcSyncStatus::Off));
    CHECK(r.model.inForce() == "Off" && r.model.status() == "Off" && !r.model.edited());
    CHECK(r.model.timecode() == "--:--:--:--");

    r.model.setMode(1);
    r.model.setInput(3);
    r.model.setInput(19);  // past the inputs: ignored
    CHECK(r.model.input() == 3 && r.model.edited());
    CHECK(r.model.apply());
    CHECK(r.sent.size() == 1 && r.sent[0] == "chase 25 in=3");

    // Refused: held, and the picks stay for the operator to correct.
    r.model.on_event(event(api::LtcSyncMode::Off, 0, api::LtcSyncStatus::Off,
                           "LTC at 25 is refused: the session's timecode runs at 30"));
    CHECK(r.model.refusal().contains("runs at 30"));
    CHECK(r.model.mode() == 1 && r.model.edited());
    r.model.setRate(3);
    CHECK(r.model.apply() && r.sent.back() == "chase 30 in=3");

    // Accepted and locked: the refusal goes, the readout is the engine's.
    api::LtcSyncReport locked;
    locked.settings.mode = api::LtcSyncMode::Chase;
    locked.settings.rate = api::LtcSyncRate::Fps30;
    locked.settings.input = 3;
    locked.status = api::LtcSyncStatus::Locked;
    locked.has_time = true;
    locked.time = {1, 0, 10, 5};
    r.model.on_event(api::ltc_sync_event(locked));
    CHECK(r.model.refusal().isEmpty() && !r.model.edited());
    CHECK(r.model.status() == "Locked" && r.model.statusKind() == "locked");
    CHECK(r.model.timecode() == "01:00:10:05");
    CHECK(r.model.inForce() == "Chase 30 fps from in_3");
    CHECK(r.model.trouble().isEmpty());
    locked.status = api::LtcSyncStatus::FreeWheel;
    locked.trouble = api::kLtcInputOverrun;
    r.model.on_event(api::ltc_sync_event(locked));
    CHECK(r.model.trouble() == "LTC input samples were dropped");
    CHECK(r.model.status() == "Free-wheel" && r.model.statusKind() == "freewheel");

    // Generate keeps its own port; revert goes back to what runs.
    r.model.setMode(2);
    r.model.setOutput(21);  // past the outputs: ignored
    CHECK(r.model.output() == 3 && r.model.argument() == "generate 30 out=3");
    r.model.revert();
    CHECK(r.model.mode() == 1 && !r.model.edited());
}

void no_engine_sync_refuses_before_sending() {
    LtcSyncModel model;
    int sends = 0;
    model.set_sender([&sends](const std::string&) { return uint64_t(++sends); });
    model.set_engine(false, 2, 2);
    model.setMode(1);
    CHECK(!model.apply());
    CHECK(sends == 0 && !model.refusal().isEmpty());
}

void through_the_adapter() {
    api::testing::FakeEngine fake;
    ControlAdapter adapter(fake);
    std::string error;
    CHECK(adapter.connect(error));
    LtcSyncModel model;
    model.set_engine(true, adapter.info().input_count, adapter.info().output_count);
    adapter.setLtcSink([&model](const api::EngineEvent& e) { model.on_event(e); });
    model.set_sender([&adapter](const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return adapter.send(api::kLtcSyncCommand, ctx);
    });
    std::vector<CommandOutcome> replies;
    adapter.poll(replies);
    CHECK(model.status() == "Off");
    model.setMode(2);
    model.setOutput(4);
    CHECK(model.apply());
    adapter.poll(replies);
    CHECK(model.inForce() == "Generate 25 fps on out_4");
    CHECK(model.statusKind() == "idle" && model.refusal().isEmpty());
}

void window_loads() {
    Rig r;
    r.model.on_event(event(api::LtcSyncMode::Chase, 2, api::LtcSyncStatus::NoSignal));
    r.model.setOpen(true);
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/SyncWindow.qml")));
    QVariantMap props;
    props.insert("sync", QVariant::fromValue(static_cast<QObject*>(&r.model)));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QObject* status = o->findChild<QObject*>("syncStatus");
    CHECK(status != nullptr && status->property("text").toString() == "No signal");
    QObject* force = o->findChild<QObject*>("syncInForce");
    CHECK(force != nullptr && force->property("text").toString() == "Chase 25 fps from in_2");
    CHECK(o->findChild<QObject*>("syncApply") != nullptr);
    CHECK(o->property("visible").toBool());
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    picks_follow_the_engine_and_apply();
    no_engine_sync_refuses_before_sending();
    through_the_adapter();
    window_loads();
    if (failures == 0) std::printf("test_ui_ltc_sync: all passed\n");
    return failures == 0 ? 0 : 1;
}
