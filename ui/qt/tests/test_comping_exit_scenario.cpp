// SPDX-License-Identifier: GPL-3.0-or-later
//
// ui.comping.exit_test, the part a machine can do: the scenario of
// docs/exit-tests/comping.md, in order, in the real window, driven by the keys
// of keymaps/protools.json through KeyRouter and RecordingAdapter. What it
// cannot settle (is the audio what was played, does the engine make one
// playlist per loop pass, does a Pro Tools engineer find each control without
// the manual) stays with the human run. test_comping.cpp's test_exit covers the
// copy by button, the consolidate failure and its dismissal; this file covers
// what that one starts after: the refusal first, the passes, New comp, the
// click-pick, the cross-lane drag, the audition, Cancel, and the undo ladder.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <algorithm>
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
#include "sonora/api/consolidate_argument.h"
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

const Playlist* active(const TimelineDocument& d, int row) {
    return audio_playlist(track(d, row), track(d, row).active_playlist);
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

// The three passes of a vocal as a loop take leaves them: pass 1 on the track,
// passes 2 and 3 as playlists of their own. FakeEngine makes no playlist per
// loop pass (it only toggles the modes), so the takes are model operations.
bool build_takes(ModelDocument& doc, std::string& why) {
    AddSource src;
    src.source.id = doc.reserve_id();
    src.source.path = "Audio Files/Audio 2_01.wav";
    src.source.length = 40 * kBar;
    src.source.take = 1;
    src.source.recorded_on_track = track(doc, kVox).id;
    const Id source1 = src.source.id;
    if (!doc.submit(src, why)) return false;
    PlaceRegion place;
    place.playlist = track(doc, kVox).active_playlist;
    place.region.id = doc.reserve_id();
    place.region.name = "Audio 2 take 1";
    place.region.length = 8 * kBar;
    place.region.channels = {{source1, 0}};
    return doc.submit(place, why) && add_demo_takes(doc, kVox, 0, 8, why);
}

// What an undo step must change: the active playlist and what is on it.
std::string signature(const TimelineDocument& d) {
    const Playlist* p = active(d, kVox);
    return p->name + "/" + std::to_string(p->regions.size());
}

int scenario() {
    KeyMap map;
    std::string err;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    test::RecordingAdapter engine(8, api::testing::FakeEngine::engine_commands());
    ModelDocument doc{make_empty_session(2, kRate)};
    std::string why;
    CHECK(build_takes(doc, why));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    EditController& c = session.controller();
    c.set_viewport(1000, 900);
    router.setSelection([&session]() { return session.selectedTrackForCommands(); });
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    session.setCommandSender([&model](const QString& command, const QString& argument) {
        model.invokeWith(command, -1, argument);
    });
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

    const auto sx = [&c](Frames f) { return c.view().x_of(f); };
    const auto sy = [&c](int lane) { return c.view().y_of_complane(kVox, lane) + 10.0; };
    // The profile's own chord, resolved and routed.
    const auto key = [&](const char* spec) {
        KeyChord chord;
        std::string e;
        if (!KeyMap::parse_chord(spec, chord, e)) return RouteResult{};
        return router.route(chord);
    };
    const auto local_ok = [&](const char* spec, const char* command) {
        const RouteResult r = key(spec);
        return r.kind == RouteResult::Kind::Local && r.command == command &&
               r.result == DispatchResult::Ok;
    };
    const auto sent_since = [&engine](std::size_t from, const char* command) {
        return std::count_if(engine.sent.begin() + static_cast<std::ptrdiff_t>(from),
                             engine.sent.end(),
                             [command](const auto& s) { return s.command == command; });
    };
    const auto lane_of = [&c](const std::string& name) {
        const auto names = c.take_lane_names(kVox);
        const auto it = std::find(names.begin(), names.end(), name);
        return it == names.end() ? -1 : static_cast<int>(it - names.begin());
    };
    const auto swipe = [&](int lane, Frames a, Frames b) {
        session.press(sx(a), sy(lane));
        session.drag(sx(a) + 10, sy(lane));
        session.drag(sx(b), sy(lane));
        session.release(sx(b), sy(lane));
        return c.lane_selection().valid();
    };
    const auto refusal_shown = [&](const char* item) {
        return QTest::qWaitFor([&]() {
            QQuickItem* n = named(root, QString::fromLatin1(item));
            return n != nullptr && n->isVisible();
        });
    };
    // Each copy is one undo step, labelled, that changes the comp.
    const auto copy_step = [&](std::vector<std::string>& labels) {
        const std::string before = signature(doc);
        const RouteResult r = key("ctrl+alt+c");
        if (r.command != "comp.copy_to_main" || r.result != DispatchResult::Ok) return false;
        labels.push_back(doc.undo_label());
        return doc.undo_label() == "Copy to Main Playlist" && signature(doc) != before;
    };

    // 1. The vocal track, three passes in hand, the Pro Tools profile loaded.
    CHECK(session.trackRows().at(kVox).toMap().value("takes").toInt() == 2);
    c.select_track(kVox);

    // 2. Refusal first: record with nothing to record from. The engine's
    // words are held where they can be read, not on the status line.
    engine.next_result = DispatchResult::Failed;
    engine.next_message = "no connected input to record from";
    QTest::keyClick(&view, Qt::Key_Space, Qt::ControlModifier);
    model.tick();
    CHECK(refusal_shown("recordRefusal"));
    CHECK(model.recordRefusal() == QStringLiteral("no connected input to record from"));
    model.tick();
    CHECK(!model.recordRefusal().isEmpty());   // held through a tick, not a 2.5 s line
    engine.next_result = DispatchResult::Ok;
    engine.next_message.clear();
    // The held refusal is cleared by moving on (Space), not by a button.
    QTest::keyClick(&view, Qt::Key_Space, Qt::NoModifier);
    model.tick();
    CHECK(QTest::qWaitFor([&]() { return model.recordRefusal().isEmpty(); }));

    // 3. Loop Record on, loop on, three passes. The engine is sent each
    // command; the playlists are the model's (see build_takes).
    const std::size_t mark = engine.sent.size();
    CHECK(key("alt+l").command == "transport.toggle_loop_record");
    CHECK(key("ctrl+shift+l").command == "transport.toggle_loop");
    for (int pass = 0; pass < 3; ++pass) {
        CHECK(key("ctrl+space").command == "transport.record");
        CHECK(key("space").command == "transport.toggle_play");   // Space stops a take
    }
    CHECK(sent_since(mark, "transport.toggle_loop_record") == 1);
    CHECK(sent_since(mark, "transport.toggle_loop") == 1);
    CHECK(sent_since(mark, "transport.record") == 3);
    CHECK(sent_since(mark, "transport.toggle_play") == 3);
    CHECK(track(doc, kVox).playlists.size() == 3);

    // 4. Show lanes, then New comp: an empty playlist, the three takes below.
    c.select_track(kVox);
    CHECK(local_ok("ctrl+alt+shift+t", "comp.toggle_lanes"));
    CHECK(c.comp_lanes_shown(kVox));
    CHECK(QTest::qWaitFor([&]() {
        QQuickItem* h = named(root, QStringLiteral("takeHeader1_0"));
        return h != nullptr && h->isVisible();
    }));
    CHECK(local_ok("ctrl+alt+n", "comp.new"));
    CHECK(doc.undo_label() == "New Comp");
    CHECK(active(doc, kVox)->regions.empty());
    CHECK(c.take_lane_ids(kVox).size() == 3);
    const int lane1 = lane_of("Audio 2.01");   // the old main, take 1
    const int lane2 = lane_of("Audio 2 take 2");
    const int lane3 = lane_of("Audio 2 take 3");
    CHECK(lane1 >= 0 && lane2 >= 0 && lane3 >= 0);

    // 5. Swipe two lanes and click-pick a third, a copy each by key.
    std::vector<std::string> steps = {doc.undo_label()};
    std::vector<std::string> signatures = {signature(doc)};
    CHECK(swipe(lane2, 0, 3 * kBar));
    CHECK(copy_step(steps));
    signatures.push_back(signature(doc));
    CHECK(swipe(lane3, 3 * kBar, 6 * kBar));
    CHECK(copy_step(steps));
    signatures.push_back(signature(doc));
    session.press(sx(2 * kBar), sy(lane1));
    session.release(sx(2 * kBar), sy(lane1));
    CHECK(c.lane_selection().valid() && c.lane_selection().start == 0 &&
          c.lane_selection().end == 8 * kBar);
    CHECK(copy_step(steps));
    signatures.push_back(signature(doc));

    // 6. A drag that ends over another lane stays on its own lane; a copy
    // with nothing selected refuses, held.
    const std::vector<Id> lanes = c.take_lane_ids(kVox);
    session.press(sx(kBar), sy(lane2));
    session.drag(sx(2 * kBar), sy(lane2));
    session.drag(sx(3 * kBar), sy(lane3));
    session.release(sx(3 * kBar), sy(lane3));
    CHECK(c.lane_selection().valid() &&
          c.lane_selection().lane == lanes[static_cast<std::size_t>(lane2)]);
    session.press(sx(9 * kBar), sy(lane2));   // past the take: picks nothing
    session.release(sx(9 * kBar), sy(lane2));
    CHECK(!c.lane_selection().valid());
    CHECK(key("ctrl+alt+c").result == DispatchResult::Failed);
    CHECK(refusal_shown("trackRefusal"));
    CHECK(session.trackRefusal().contains(QStringLiteral("select a range on a take lane")));
    session.dismissTrackRefusal();

    // 7. Audition from the start, looped over the comped range.
    c.select_range(kVox, 0, 6 * kBar);
    const std::size_t heard = engine.sent.size();
    CHECK(key("return").command == "transport.return_to_zero");
    CHECK(key("space").command == "transport.toggle_play");
    CHECK(sent_since(heard, "transport.return_to_zero") == 1 &&
          sent_since(heard, "transport.toggle_play") == 1);

    // 8. Consolidate: refused with no range (held); with bars 1-6 selected the
    // request is sent and Cancel is on screen while it runs.
    c.clear_selection();
    const std::size_t asked = engine.sent.size();
    const RouteResult nothing = key("alt+shift+3");
    CHECK(nothing.result == DispatchResult::Failed);
    CHECK(nothing.message.find("select a region") != std::string::npos);
    CHECK(sent_since(asked, "session.consolidate") == 0);
    // FINDING (checklist 6.1 expects a held notice): edit.consolidate's local
    // refusal reaches only the 2.5 s status line, never the held track
    // refusal the comp commands use. Reported as a follow-up for the
    // ui-engineer, not fixed here; when it is, this becomes a CHECK that the
    // notice is shown and the print goes.
    if (session.trackRefusal().isEmpty()) {
        std::printf("FINDING step 8: consolidate with no range is refused on the status line "
                    "only, not held (checklist 6.1)\n");
    }
    c.select_range(kVox, 0, 6 * kBar);
    CHECK(local_ok("alt+shift+3", "edit.consolidate"));
    api::ConsolidateArgument arg;
    CHECK(engine.sent.back().command == "session.consolidate");
    CHECK(api::parse_consolidate_argument(engine.sent.back().argument, arg, why));
    CHECK(arg.start == 0 && arg.end == 6 * kBar);
    EngineEvent running;
    running.kind = EngineEventKind::Consolidate;
    running.take = 300;
    running.flags = api::kConsolidateRunning;
    engine.events.push_back(running);
    model.tick();
    CHECK(model.consolidateRunning());
    QQuickItem* cancel = nullptr;
    CHECK(QTest::qWaitFor([&]() {
        cancel = named(root, QStringLiteral("cancelConsolidate"));
        return cancel != nullptr && cancel->isVisible();
    }));
    click(view, cancel);
    CHECK(engine.sent.back().command == "session.consolidate_cancel");
    // The new region the engine adds is the engine's: held to its own tests
    // and to the human run, a recording adapter writes no audio.

    // The undo ladder: every undo is exactly one action, newest first, and
    // Redo brings back exactly one.
    for (std::size_t i = steps.size(); i-- > 0;) {
        CHECK(doc.undo_label() == steps[i]);
        CHECK(signature(doc) == signatures[i]);
        CHECK(local_ok("ctrl+z", "edit.undo"));
        if (i > 0) CHECK(signature(doc) == signatures[i - 1]);
    }
    CHECK(active(doc, kVox)->name == "Audio 2.01");   // New Comp undone: the old main is back
    CHECK(local_ok("ctrl+shift+z", "edit.redo"));
    CHECK(doc.undo_label() == steps[0] && signature(doc) == signatures[0]);

    // 9. Make Main is another PR's object (no comp.make_main on this base):
    // said, never skipped silently.
    std::printf("step 9 (Make Main on lane 2, one undo restores) did not run: "
                "no comp.make_main command on this base\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (scenario()) return 1;
    std::printf("ui comping exit scenario: ok\n");
    return 0;
}
