// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Interfaces (ADR-0289, protocol 102): the rows follow the engine's
// DeviceSet event and the state block's interface words; a follower with no
// live read is "Follower" and shows no drift of its own invention; the
// master radio and Measure send the engine's commands and nothing else; a
// refusal is held until the next command; an engine without audio.device_set
// sends nothing and says why; the pickers' headings are numbers only and
// number across interfaces as the engine does; the event reaches the model
// through ControlAdapter; and InterfacesPanel.qml loads against it.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QVariantMap>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "interface_text.h"
#include "interfaces_model.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

// Delegates a Repeater makes hang off the visual tree, not the object tree,
// which findChild() walks.
QObject* find(QObject* root, const char* name) {
    if (root->objectName() == QLatin1String(name)) return root;
    for (QObject* c : root->children()) {
        if (QObject* f = find(c, name)) return f;
    }
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        for (QQuickItem* c : item->childItems()) {
            if (QObject* f = find(c, name)) return f;
        }
    }
    return nullptr;
}

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

struct Sent {
    std::string command;
    std::string argument;
};

api::InterfaceInfo info(uint32_t n, const char* key, uint32_t in, uint32_t out, bool master) {
    api::InterfaceInfo i;
    i.unit_key = key;
    i.display_index = n;
    i.in_channels = in;
    i.out_channels = out;
    i.master = master;
    i.in_latency = 64;
    i.out_latency = 96;
    return i;
}

api::DeviceSetReport two_interfaces() {
    api::DeviceSetReport r;
    r.interfaces = {info(1, "usb-0:1", 18, 20, true), info(2, "usb-0:2", 8, 8, false)};
    return r;
}

struct Rig {
    InterfacesModel model;
    std::vector<Sent> sent;
    bool capable = true;
    Rig() {
        model.set_link(
            [this](const std::string& c, const std::string& a) {
                sent.push_back({c, a});
                return uint64_t(sent.size());
            },
            [this]() { return capable; }, []() { return 48000u; },
            [](uint64_t id) { return QStringLiteral("Track %1").arg(id); });
    }
};

QVariantMap row(const InterfacesModel& m, int i) { return m.rows().at(i).toMap(); }

void rows_follow_the_report() {
    Rig r;
    CHECK(!r.model.reported() && r.model.rows().isEmpty());
    r.model.on_report(two_interfaces());
    CHECK(r.model.reported() && r.model.multiple() && r.model.rows().size() == 2);
    const QVariantMap a = row(r.model, 0);
    const QVariantMap b = row(r.model, 1);
    CHECK(a["name"].toString() == "Interface 1" && a["stateText"].toString() == "Master" && a["master"].toBool());
    CHECK(a["channels"].toString() == "18 in / 20 out");
    // No live read: a follower is only a follower, with no drift or xruns invented.
    CHECK(b["name"].toString() == "Interface 2" && b["stateText"].toString() == "Follower");
    CHECK(b["drift"].toString() == "-" && b["xruns"].toString() == "-");
    CHECK(a["drift"].toString().isEmpty());
    CHECK(r.model.masterName() == "Interface 1");
    // The unit key is what the commands carry and never what a row says.
    CHECK(!a["name"].toString().contains("usb") && !a["channels"].toString().contains("usb"));
    CHECK(a["latency"].toString() == "in 64 frames, 1.3 ms; out 96 frames, 2.0 ms");
    CHECK(a["latencyKind"].toString() == "driver's report");
}

void live_words_give_lock_drift_and_latency() {
    Rig r;
    r.model.on_report(two_interfaces());
    api::InterfaceFields f1;
    f1.display_index = 1;
    f1.master = true;
    f1.lock = api::InterfaceLock::Locked;
    api::InterfaceFields f2;
    f2.display_index = 2;
    f2.lock = api::InterfaceLock::Locking;
    f2.ratio_ppb = 12300;
    f2.xruns = 3;
    f2.in_latency = 480;
    f2.out_latency = 480;
    f2.latency_measured = true;
    r.model.set_live({f1, f2});
    QVariantMap b = row(r.model, 1);
    CHECK(b["state"].toString() == "locking" && b["stateText"].toString() == "Locking");
    CHECK(b["drift"].toString() == "+12.3 ppm" && b["xruns"].toString() == "3");
    CHECK(b["latency"].toString() == "in 480 frames, 10.0 ms; out 480 frames, 10.0 ms");
    CHECK(b["latencyKind"].toString() == "measured");
    // A follower that is not locked is why Record would be refused: said now.
    CHECK(r.model.armHint() == "cannot record: Interface 2 is not locked to the clock master yet");
    f2.lock = api::InterfaceLock::Locked;
    r.model.set_live({f1, f2});
    CHECK(row(r.model, 1)["stateText"].toString() == "Locked" && r.model.armHint().isEmpty());
    f2.lock = api::InterfaceLock::Pinned;
    f2.ratio_ppb = 0;
    r.model.set_live({f1, f2});
    CHECK(row(r.model, 1)["stateText"].toString() == "Pinned" && r.model.armHint().isEmpty());
    f2.lock = api::InterfaceLock::Gone;
    r.model.set_live({f1, f2});
    CHECK(row(r.model, 1)["stateText"].toString() == "Lost");
    CHECK(r.model.armHint() == "cannot record: Interface 2 is gone");
}

void master_and_measure_send_the_engines_commands() {
    Rig r;
    r.model.on_report(two_interfaces());
    CHECK(!row(r.model, 0)["canMaster"].toBool() && row(r.model, 1)["canMaster"].toBool());
    CHECK(r.model.setMaster("usb-0:2"));
    CHECK(r.sent.size() == 1 && r.sent[0].command == "devices.set_master" && r.sent[0].argument == "usb-0:2");
    // What is shown changes only when the engine says so.
    CHECK(row(r.model, 0)["master"].toBool() && !row(r.model, 1)["master"].toBool());
    CHECK(r.model.measure("usb-0:1"));
    CHECK(r.sent.back().command == "devices.measure_latency" && r.sent.back().argument == "usb-0:1");
    CHECK(r.model.refresh() && r.sent.back().command == "devices.list" && r.sent.back().argument.empty());
}

void a_refusal_is_held_until_the_next_command() {
    Rig r;
    api::DeviceSetReport rep = two_interfaces();
    rep.refused = "cannot change the clock master while a take records";
    r.model.on_report(rep);
    CHECK(r.model.refusal() == "cannot change the clock master while a take records");
    // Another report with the same text, and a poll tick, leave it standing.
    r.model.set_live({});
    CHECK(!r.model.refusal().isEmpty());
    // The operator's next choice drops it, and the engine's next report decides.
    CHECK(r.model.setMaster("usb-0:2"));
    CHECK(r.model.refusal().isEmpty());
    rep.refused.clear();
    r.model.on_report(rep);
    CHECK(r.model.refusal().isEmpty());
    r.model.on_report([&] { auto x = rep; x.refused = "again"; return x; }());
    r.model.dismissRefusal();
    CHECK(r.model.refusal().isEmpty());
}

void an_engine_with_one_device_sends_nothing() {
    Rig r;
    r.capable = false;
    CHECK(!r.model.setMaster("usb-0:2") && !r.model.measure("usb-0:2") && !r.model.refresh());
    CHECK(r.sent.empty() && !r.model.refusal().isEmpty());
    CHECK(!r.model.available());
}

void pickers_say_numbers_across_interfaces() {
    Rig r;
    // Nothing known, or one interface: no headings, one unnamed group.
    QVariantList g = r.model.inputGroups(36);
    CHECK(g.size() == 1 && g[0].toMap()["name"].toString().isEmpty() && g[0].toMap()["count"].toInt() == 36);
    CHECK(r.model.outputInterface(0).isEmpty());
    r.model.on_report(two_interfaces());
    g = r.model.inputGroups(26);
    CHECK(g.size() == 2);
    CHECK(g[0].toMap()["name"].toString() == "Interface 1" && g[0].toMap()["first"].toInt() == 0 &&
          g[0].toMap()["count"].toInt() == 18);
    CHECK(g[1].toMap()["name"].toString() == "Interface 2" && g[1].toMap()["first"].toInt() == 18 &&
          g[1].toMap()["count"].toInt() == 8);
    // Interface 1's channels first: Input 19 is Interface 2's first.
    CHECK(r.model.outputInterface(19) == "Interface 1" && r.model.outputInterface(20) == "Interface 2");
    CHECK(r.model.outputInterface(28).isEmpty());
    // Counts that do not match what the engine lists: no headings, not wrong ones.
    g = r.model.inputGroups(30);
    CHECK(g.size() == 1 && g[0].toMap()["name"].toString().isEmpty());
}

void the_event_reaches_the_model_through_the_adapter() {
    api::testing::FakeEngine fake;
    ControlAdapter adapter(fake);
    std::string error;
    CHECK(adapter.connect(error));
    InterfacesModel model;
    adapter.setInterfacesSink([&model](const api::EngineEvent& e) {
        api::DeviceSetReport rep;
        std::string why;
        if (api::decode_device_set(e.text, rep, why)) model.on_report(rep);
    });
    fake.post_event(api::to_event(two_interfaces()));
    std::vector<CommandOutcome> replies;
    adapter.poll(replies);
    CHECK(model.reported() && model.rows().size() == 2);
    // The shell's own events never carry it.
    std::vector<EngineEvent> events;
    adapter.take_events(events);
    for (const EngineEvent& e : events) CHECK(e.text.find("usb-0") == std::string::npos);
}

void panel_loads() {
    Rig r;
    r.model.on_report(two_interfaces());
    r.model.setOpen(true);
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/InterfacesPanel.qml")));
    QVariantMap props;
    props.insert("ifaces", QVariant::fromValue(static_cast<QObject*>(&r.model)));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    CHECK(o->property("visible").toBool());
    QObject* name = find(o, "interfaceName1");
    CHECK(name != nullptr && name->property("text").toString().startsWith("Interface 2"));
    QObject* state = find(o, "interfaceState0");
    CHECK(state != nullptr && state->property("text").toString() == "Master");
    CHECK(find(o, "interfaceMeasure1") != nullptr);
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    rows_follow_the_report();
    live_words_give_lock_drift_and_latency();
    master_and_measure_send_the_engines_commands();
    a_refusal_is_held_until_the_next_command();
    an_engine_with_one_device_sends_nothing();
    pickers_say_numbers_across_interfaces();
    the_event_reaches_the_model_through_the_adapter();
    panel_loads();
    if (failures == 0) std::printf("test_ui_interfaces: all passed\n");
    return failures == 0 ? 0 : 1;
}
