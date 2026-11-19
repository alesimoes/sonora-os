// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Make Main" on a take lane header (ADR-0049, update of 2026-11-18): the
// lane becomes the track's active playlist, the former main shows as a lane,
// one undo restores both, and while a take is open the click is refused with
// the held track notice and nothing changes.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "comping_demo.h"
#include "edit_controller.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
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

constexpr uint32_t kRate = 48000;
constexpr Frames kBar = 2 * kRate;
constexpr int kVox = 1;

const TrackEdit& track(const TimelineDocument& d, int row) {
    return *d.snapshot().edit->tracks[static_cast<std::size_t>(row)];
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void click(QQuickView& view, QQuickItem* item) {
    view.grabWindow();
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

bool contains(const std::vector<std::string>& v, const std::string& s) {
    for (const auto& x : v) {
        if (x == s) return true;
    }
    return false;
}

int test_make_main() {
    KeyMap map;
    std::string err;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    test::RecordingAdapter engine(8, api::testing::FakeEngine::engine_commands());
    ModelDocument doc{make_empty_session(2, kRate)};
    std::string why;
    AddSource src;
    src.source.id = doc.reserve_id();
    src.source.path = "Audio Files/Audio 2_01.wav";
    src.source.length = 40 * kBar;
    src.source.take = 1;
    src.source.recorded_on_track = track(doc, kVox).id;
    const Id source1 = src.source.id;
    CHECK(doc.submit(src, why));
    PlaceRegion place;
    place.playlist = track(doc, kVox).active_playlist;
    place.region.id = doc.reserve_id();
    place.region.name = "Audio 2 take 1";
    place.region.position = 0;
    place.region.length = 8 * kBar;
    place.region.channels = {{source1, 0}};
    CHECK(doc.submit(place, why));
    CHECK(add_demo_takes(doc, kVox, 0, 8, why));

    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    session.controller().set_viewport(1000, 900);
    std::vector<bool> armed{false, false};
    session.setEngineTracks([&armed]() { return armed; }, []() { return 2; });
    router.setSelection([&session]() { return session.selectedTrackForCommands(); });
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);

    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    model.routeKeysFrom(&view);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();
    EditController& c = session.controller();

    QQuickItem* takes = nullptr;
    CHECK(QTest::qWaitFor([&]() {
        takes = named(root, QStringLiteral("takes1"));
        return takes != nullptr && takes->isVisible();
    }));
    click(view, takes);
    CHECK(c.comp_lanes_shown(kVox));
    QQuickItem* make = nullptr;
    CHECK(QTest::qWaitFor([&]() {
        make = named(root, QStringLiteral("makeMain1_0"));
        return make != nullptr && make->isVisible();
    }));

    const std::string old_main = c.active_playlist_name(kVox);
    const std::string lane = c.take_lane_names(kVox).at(0);
    CHECK(old_main != lane && !contains(c.take_lane_names(kVox), old_main));

    // A take is open on this track: refused, held, nothing changed.
    armed[kVox] = true;
    TransportSnapshot rec;
    rec.state = TransportMode::Recording;
    session.onTransport(rec, true);
    click(view, make);
    CHECK(c.active_playlist_name(kVox) == old_main);
    CHECK(session.trackRefusal().contains(QStringLiteral("stop recording")));
    CHECK(session.undoText() != QStringLiteral("Undo Choose Playlist"));

    // Stopped: the lane becomes the main and the old main is a lane.
    TransportSnapshot stopped;
    session.onTransport(stopped, true);
    armed[kVox] = false;
    click(view, make);
    CHECK(c.active_playlist_name(kVox) == lane);
    CHECK(contains(c.take_lane_names(kVox), old_main));
    CHECK(!contains(c.take_lane_names(kVox), lane));
    CHECK(session.trackRefusal().isEmpty());
    CHECK(session.undoText() == QStringLiteral("Undo Choose Playlist"));

    // One undo step puts both back.
    CHECK(c.undo(why));
    CHECK(c.active_playlist_name(kVox) == old_main);
    CHECK(contains(c.take_lane_names(kVox), lane));
    CHECK(!contains(c.take_lane_names(kVox), old_main));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (test_make_main()) return 1;
    std::printf("ui comping make main: ok\n");
    return 0;
}
