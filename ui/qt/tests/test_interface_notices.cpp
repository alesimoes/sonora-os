// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the operator must see with two or more interfaces (ADR-0289, protocol
// 102): the missing-interface dialog on a reopen (Skip keeps the tracks with
// a reason until the interface returns; Stop cancels the open and goes back
// to the session shown before it), the held "Interface N lost at <time>"
// banner with the take kept, per-session state that goes when a session
// opens, and a 101 engine's text-only notice. Nothing here waits on a clock:
// the lost time comes from the master frame and the session's rate.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QSignalSpy>
#include <QVariantMap>
#include <cstdio>
#include <string>
#include <vector>

#include "interface_text.h"
#include "interfaces_hookup.h"
#include "interfaces_model.h"
#include "register_types.h"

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

api::InterfaceInfo info(uint32_t n, const char* key, bool master) {
    api::InterfaceInfo i;
    i.unit_key = key;
    i.display_index = n;
    i.in_channels = 8;
    i.out_channels = 8;
    i.master = master;
    return i;
}

api::DeviceSetReport with_missing() {
    api::DeviceSetReport r;
    r.interfaces = {info(1, "usb-0:1", true)};
    api::UnassignedTracks u;
    u.unit_key = "usb-0:9";
    u.tracks = {11, 12};
    r.unassigned = {u};
    return r;
}

InterfacesModel* make(InterfacesModel& m) {
    m.set_link([](const std::string&, const std::string&) { return uint64_t(1); },
               []() { return true; }, []() { return 48000u; },
               [](uint64_t id) { return id == 11 ? QStringLiteral("Kick") : QStringLiteral("Snare"); });
    return &m;
}

void missing_interface_asks_and_skip_keeps_the_tracks() {
    InterfacesModel m;
    make(m);
    m.on_session_opened();
    m.on_report(with_missing());
    CHECK(m.missingOpen());
    // Numbers, not the unit key, and what each choice does.
    CHECK(m.missingText().contains("Missing interface 1 (2 tracks)"));
    CHECK(!m.missingText().contains("usb-0:9"));
    CHECK(m.missingText().contains("Skip") && m.missingText().contains("Stop"));
    m.skip();
    CHECK(!m.missingOpen());
    // Skipped tracks stay listed, by name, with the reason, until it returns.
    const QVariantList u = m.unassigned();
    CHECK(u.size() == 1);
    CHECK(u[0].toMap()["tracks"].toStringList() == QStringList({"Kick", "Snare"}));
    CHECK(u[0].toMap()["reason"].toString() == "Missing interface 1 is not connected; input is none until it returns");
    // The same standing report again does not ask twice.
    m.on_report(with_missing());
    CHECK(!m.missingOpen() && m.unassigned().size() == 1);
    // It returns: the list empties, and a later loss asks again.
    api::DeviceSetReport back;
    back.interfaces = {info(1, "usb-0:1", true), info(2, "usb-0:9", false)};
    m.on_report(back);
    CHECK(m.unassigned().isEmpty() && !m.missingOpen());
    m.on_report(with_missing());
    CHECK(m.missingOpen());
}

void stop_cancels_the_open() {
    InterfacesModel m;
    make(m);
    m.on_report(with_missing());
    QSignalSpy cancelled(&m, &InterfacesModel::openCancelled);
    m.stop();
    CHECK(cancelled.count() == 1);
    CHECK(cancelled.at(0).at(0).toString().contains("Missing interface 1"));
    CHECK(!m.missingOpen());
}

void stop_goes_back_to_the_session_before() {
    std::vector<QString> reopened;
    std::vector<QString> held;
    OpenCancel c;
    c.previous_file = []() { return QStringLiteral("/s/before.sonora"); };
    c.reopen = [&reopened](const QString& f) { reopened.push_back(f); return true; };
    c.hold = [&held](const QString& n) { held.push_back(n); };
    c("why");
    CHECK(reopened.size() == 1 && reopened[0] == "/s/before.sonora" && held.empty());
    // Nothing to go back to, or it will not open: a held notice, never silence.
    c.previous_file = []() { return QString(); };
    c("no saved one");
    CHECK(held.size() == 1 && held[0].contains("no saved one") && reopened.size() == 1);
    c.previous_file = []() { return QStringLiteral("/s/gone.sonora"); };
    c.reopen = [](const QString&) { return false; };
    c("again");
    CHECK(held.size() == 2 && held[1].contains("/s/gone.sonora"));
}

void a_new_session_forgets_the_last_ones_choices() {
    InterfacesModel m;
    make(m);
    m.on_report(with_missing());
    m.skip();
    CHECK(!m.missingOpen());
    // Another session opens: the interface being missing is asked about again.
    m.on_session_opened();
    m.on_report(with_missing());
    CHECK(m.missingOpen());
    // A loss dismissed in one session shows again in the next.
    api::DeviceSetReport lost;
    lost.interfaces = {info(1, "usb-0:1", true)};
    lost.lost = {{2, false, 48000 * 192}};
    m.on_report(lost);
    CHECK(m.lostBanners().size() == 1);
    m.dismissLost(0);
    CHECK(m.lostBanners().isEmpty());
    m.on_session_opened();
    CHECK(m.lostBanners().size() == 1);
}

void a_lost_follower_is_a_held_banner_with_the_take_kept() {
    InterfacesModel m;
    make(m);
    api::DeviceSetReport r;
    r.interfaces = {info(1, "usb-0:1", true), info(2, "usb-0:2", false)};
    r.lost = {{2, false, 48000ull * 192 + 24000}};
    m.on_report(r);
    const QStringList b = m.lostBanners();
    CHECK(b.size() == 1 && b[0] == "Interface 2 lost at 0:03:12.500; the take is kept");
    CHECK(m.rows().at(1).toMap()["stateText"].toString() == "Lost");
    // Live words arriving do not clear it, and neither does a repeated report.
    m.set_live({});
    m.on_report(r);
    CHECK(m.lostBanners().size() == 1);
    m.dismissLost(5);   // out of range: ignored
    CHECK(m.lostBanners().size() == 1);
    m.dismissLost(0);
    CHECK(m.lostBanners().isEmpty());
    // The master's loss says the transport stopped, and that the take is kept.
    r.lost = {{1, true, 48000}};
    m.on_report(r);
    CHECK(m.lostBanners().at(0) ==
          "Interface 1 lost at 0:00:01.000; the take is kept, but it was the clock master: the transport stopped");
}

void a_101_engine_has_only_its_text() {
    InterfacesModel m;
    make(m);
    api::DeviceSetReport r;
    r.interfaces = {info(1, "usb-0:1", true), info(2, "usb-0:2", false)};
    r.refused = "Interface 2 was lost at frame 9216000; the take is kept";
    m.on_report(r);
    // No lists: no dialog and no banner of ours; the engine's text is held.
    CHECK(!m.missingOpen() && m.lostBanners().isEmpty() && m.unassigned().isEmpty());
    CHECK(m.refusal() == "Interface 2 was lost at frame 9216000; the take is kept");
}

void wording_is_numbers_only() {
    CHECK(clock_time_text(0, 48000) == "0:00:00.000");
    CHECK(clock_time_text(48000ull * 3661, 48000) == "1:01:01.000");
    CHECK(clock_time_text(5, 0) == "frame 5");
    CHECK(drift_text(-4500) == "-4.5 ppm" && drift_text(0) == "0.0 ppm");
    api::UnassignedTracks present;
    present.display_index = 3;
    present.unit_key = "usb-0:3";
    CHECK(unassigned_label(present, 0) == "Interface 3");
    CHECK(unassigned_reason(present, 0).find("usb") == std::string::npos);
    const std::vector<api::InterfaceInfo> two = {info(1, "a", true), info(2, "b", false)};
    CHECK(io_owner(io_ranges(two, true), 7) == 1 && io_owner(io_ranges(two, true), 8) == 2 &&
          io_owner(io_ranges(two, true), 16) == 0);
}

void notices_load() {
    InterfacesModel m;
    make(m);
    api::DeviceSetReport r = with_missing();
    r.lost = {{1, false, 48000}};
    m.on_report(r);
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/InterfacesNotices.qml")));
    QVariantMap props;
    props.insert("ifaces", QVariant::fromValue(static_cast<QObject*>(&m)));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QObject* dialog = find(o, "missingInterfaceDialog");
    CHECK(dialog != nullptr && dialog->property("visible").toBool());
    CHECK(find(o, "missingInterfaceSkip") != nullptr);
    CHECK(find(o, "missingInterfaceStop") != nullptr);
    CHECK(find(o, "interfaceLost0") != nullptr);
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    missing_interface_asks_and_skip_keeps_the_tracks();
    stop_cancels_the_open();
    stop_goes_back_to_the_session_before();
    a_new_session_forgets_the_last_ones_choices();
    a_lost_follower_is_a_held_banner_with_the_take_kept();
    a_101_engine_has_only_its_text();
    wording_is_numbers_only();
    notices_load();
    if (failures == 0) std::printf("test_ui_interface_notices: all passed\n");
    return failures == 0 ? 0 : 1;
}
