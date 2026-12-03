// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's RANGE from a timeline marker (ADR-0302 amendment): a
// range marker is its own range, a point marker runs to the next marker or
// the session's end, a range marker named "bounce" is what the window opens
// on, and a marker that names nothing is refused in the block before OK. The
// window is driven over FakeEngine's wire, Offline, Real time and a Tracks
// source, since they all send the same range.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "bounce_range.h"
#include "bounce_range_markers.h"
#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"
#include "sonora/api/bounce_source.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;
constexpr int kTracks = 2;
// The owner's session: one range marker "bounce" at 214367, 9904162 long.
constexpr Frames kBounceAt = 214367;
constexpr Frames kBounceLength = 9904162;
constexpr Frames kTail = 3 * kRate;

Marker marker(Id id, Frames at, const char* name, Frames length = 0) {
    Marker m;
    m.id = id;
    m.position = at;
    m.name = name;
    m.length = length;
    return m;
}

int bounds_of_range_and_point_markers() {
    const std::vector<Marker> ms = {marker(1, 48000, "Intro"), marker(2, 48000, "Also intro"),
                                    marker(3, kBounceAt, "bounce", kBounceLength),
                                    marker(4, 960000, "Outro")};
    const Frames end_of_session = 1440000;
    Frames a = 0, b = 0;
    std::string why;
    // A range marker: its own range, even past the last region.
    CHECK(bounce_marker_bounds(ms, 3, end_of_session, a, b, why));
    CHECK(a == kBounceAt && b == kBounceAt + kBounceLength);
    // A point marker: to the next one that starts after it, not to its twin.
    CHECK(bounce_marker_bounds(ms, 1, end_of_session, a, b, why));
    CHECK(a == 48000 && b == kBounceAt);
    // The last one: to the session's end.
    CHECK(bounce_marker_bounds(ms, 4, end_of_session, a, b, why));
    CHECK(a == 960000 && b == end_of_session);
    // Refusals: no markers, a gone id, a marker at or past the end.
    CHECK(!bounce_marker_bounds({}, 1, end_of_session, a, b, why) && why.rfind("No markers", 0) == 0);
    CHECK(!bounce_marker_bounds(ms, 99, end_of_session, a, b, why) && why == "Choose a marker.");
    CHECK(!bounce_marker_bounds(ms, 4, 960000, a, b, why));
    CHECK(why.find("past the end of the session") != std::string::npos);
    return 0;
}

int default_is_the_bounce_range_marker() {
    CHECK(default_bounce_marker({}) == 0);
    // A point marker named bounce is not a range: no default.
    CHECK(default_bounce_marker({marker(1, 0, "bounce")}) == 0);
    CHECK(default_bounce_marker({marker(1, 0, "Verse", 10), marker(7, 5, "BOUNCE", 10)}) == 7);
    CHECK(default_bounce_marker({marker(1, 0, "bounce 2", 10)}) == 0);
    return 0;
}

int plan_of_a_marker() {
    sonora::model::SessionSettings s;
    s.sample_rate = kRate;
    BounceRangeInput in;
    in.kind = parse_bounce_range_kind("marker");
    in.session_end = 1440000;
    in.format = TimeFormat::Samples;
    BounceRangePlan p = plan_bounce_range(in, s);
    CHECK(!p.ok && !p.markers_available && p.why.rfind("No markers", 0) == 0);
    in.markers = {marker(3, kBounceAt, "bounce", kBounceLength)};
    in.marker = 3;
    p = plan_bounce_range(in, s);
    // The tail follows a part of the session: on, past the marker's end.
    CHECK(p.ok && p.markers_available && p.start == kBounceAt);
    CHECK(p.end == kBounceAt + kBounceLength + kTail && p.tail_on);
    CHECK(p.label.rfind("marker \"bounce\"", 0) == 0);
    return 0;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void press(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    if (item != nullptr) QMetaObject::invokeMethod(item, "clicked", Q_ARG(QVariant, QVariant()));
    QCoreApplication::processEvents();
}

bool shown(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr && item->isVisible();
}

bool on(QQuickItem* win, const char* name, const char* prop) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr && item->property(prop).toBool();
}

QString text_of(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr ? item->property("text").toString() : QStringLiteral("<none>");
}

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(kTracks, kRate)};
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{doc, peaks, true};
    std::string sent;
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         if (c == "mix.bounce") sent = ctx.argument;
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    QTemporaryDir dir;
    QQuickView view;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        c.capabilities = {api::kCapabilityBounce, api::kCapabilityBounceSource,
                          api::kCapabilityBounceRange};
        return c;
    }
    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        router.prepare({});
    }
    bool start() {
        std::string error;
        if (!engine.connect(error)) return false;
        for (int i = 0; i < 8; ++i) shell.tick();
        return doc.synced();
    }
    bool add(const char* name, Frames at, Frames length = 0) {
        std::string why;
        const bool ok = session.controller().add_marker(name, {at, length}, why);
        for (int i = 0; i < 8; ++i) shell.tick();
        return ok;
    }
    QQuickItem* open() {
        if (view.status() == QQuickView::Null) {
            view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&shell)},
                                       {QStringLiteral("session"), QVariant::fromValue(&session)}});
            view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
            view.resize(1280, 1500);
            view.show();
            if (view.status() != QQuickView::Ready || !QTest::qWaitForWindowExposed(&view)) return nullptr;
        }
        shell.invoke(QStringLiteral("window.bounce"), -1);
        QQuickItem* win = named(view.rootObject(), QStringLiteral("bounceWindow"));
        return win != nullptr && win->isVisible() ? win : nullptr;
    }
    void close() {
        shell.invoke(QStringLiteral("window.bounce"), -1);
        QCoreApplication::processEvents();
    }
    void finish(QQuickItem* win) {
        for (int i = 0; i < 8; ++i) shell.tick();
        press(win, "bounceDismiss");
    }
    api::BounceOptions bounce(QQuickItem* win) {
        sent.clear();
        press(win, "bounceStart");
        api::BounceOptions o;
        std::string why;
        api::parse_bounce_argument(sent, o, why);
        finish(win);
        return o;
    }
};

int window_without_markers() {
    Rig r;
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    // Today's default, and Marker greyed and saying why.
    CHECK(win->property("rangeKind").toString() == QStringLiteral("whole"));
    CHECK(!on(win, "bounceRangeMarker", "available"));
    CHECK(text_of(win, "bounceRangeMarker") == QStringLiteral("No markers"));
    press(win, "bounceRangeMarker");
    CHECK(!shown(win, "bounceMarkerPicker") && shown(win, "bounceRangeWhy"));
    CHECK(text_of(win, "bounceRangeWhy").startsWith(QStringLiteral("No markers")));
    CHECK(!on(win, "bounceStart", "available"));
    return 0;
}

int window_opens_on_the_bounce_marker() {
    Rig r;
    CHECK(r.start());
    // Session end with no regions is one minute: 2880000 frames.
    CHECK(r.add("Verse", 48000));
    CHECK(r.add("bounce", kBounceAt, kBounceLength));
    CHECK(r.add("Late", 3000000));
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(win->property("rangeKind").toString() == QStringLiteral("marker"));
    CHECK(on(win, "bounceRangeMarker", "active") && shown(win, "bounceMarkerPicker"));
    CHECK(text_of(win, "bounceTitle").contains(QStringLiteral("marker \"bounce\"")));
    CHECK(on(win, "bounceMarkerPick1", "active") && text_of(win, "bounceMarkerPick1").startsWith(QStringLiteral("bounce")));
    api::BounceOptions o = r.bounce(win);
    CHECK(o.mode == api::BounceMode::Offline);
    CHECK(o.start == kBounceAt && o.end == static_cast<uint64_t>(kBounceAt + kBounceLength + kTail));

    // Real time sends the same range.
    QMetaObject::invokeMethod(win, "chooseMode", Q_ARG(QVariant, true));
    o = r.bounce(win);
    CHECK(o.mode == api::BounceMode::RealTime && o.start == kBounceAt);
    CHECK(o.end == static_cast<uint64_t>(kBounceAt + kBounceLength + kTail));
    QMetaObject::invokeMethod(win, "chooseMode", Q_ARG(QVariant, false));

    // A point marker: to the next marker.
    press(win, "bounceMarkerPick0");
    CHECK(on(win, "bounceMarkerPick0", "active") && !on(win, "bounceMarkerPick1", "active"));
    CHECK(text_of(win, "bounceRangeSummary").startsWith(QStringLiteral("From ")));
    CHECK(text_of(win, "bounceMarkerPick0").endsWith(QStringLiteral("(to the next marker)")));
    o = r.bounce(win);
    CHECK(o.start == 48000 && o.end == static_cast<uint64_t>(kBounceAt + kTail));

    // A Tracks source, one file each, takes the same range.
    QMetaObject::invokeMethod(win, "setSource", Q_ARG(QVariant, QStringLiteral("tracks")));
    win->setProperty("tracksOn", QVariantList{0});
    QMetaObject::invokeMethod(win, "setEach", Q_ARG(QVariant, true));
    QCoreApplication::processEvents();
    o = r.bounce(win);
    CHECK(o.source.kind == api::BounceSourceKind::Tracks && o.start == 48000);
    QMetaObject::invokeMethod(win, "setSource", Q_ARG(QVariant, QStringLiteral("main")));

    // Past the session's end: refused in the block, OK off.
    press(win, "bounceMarkerPick2");
    CHECK(shown(win, "bounceRangeWhy") && !on(win, "bounceStart", "available"));
    CHECK(text_of(win, "bounceRangeWhy").contains(QStringLiteral("past the end of the session")));

    // Per-session state resets on the next opening: back on "bounce".
    r.close();
    win = r.open();
    CHECK(win != nullptr && on(win, "bounceMarkerPick1", "active"));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (bounds_of_range_and_point_markers()) return 1;
    if (default_is_the_bounce_range_marker()) return 1;
    if (plan_of_a_marker()) return 1;
    if (window_without_markers()) return 1;
    if (window_opens_on_the_bounce_marker()) return 1;
    std::printf("ui bounce range markers: ok\n");
    return 0;
}
