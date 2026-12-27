// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch editor from where the plug-ins are: the track's insert menu, the
// region's right-click menu and the "Pitch" marker, in the real Main.qml on a
// demo session. Each acts on its own track, says why when greyed, and leaves
// the automation lanes' right-click alone.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cmath>
#include <memory>

#include "insert_controller.h"
#include "menu_fixture.h"
#include "pitch_panel_controller.h"
#include "pitch_panel_hookup.h"
#include "pitch_tuned_tracks.h"
#include "sonora/api/pitch_tune.h"
#include "sonora/ui_pitch/take_source.h"

using namespace menu_test;

namespace {

constexpr uint32_t kRate = 48000;

std::unique_ptr<PitchPanelController> panel_on(Window& w, bool* available, bool* tuned,
                                               std::string* held) {
    auto capture = [](PitchCapture& cap, std::string&) {
        cap.region.id = 1;
        cap.region.length = kRate;
        cap.region.rate = kRate;
        cap.region.name = "Lead";
        cap.mono.resize(kRate);
        for (std::size_t i = 0; i < cap.mono.size(); ++i) {
            cap.mono[i] = float(0.4 * std::sin(6.283185307179586 * 440.0 * double(i) / kRate));
        }
        return true;
    };
    auto capability = [available] {
        ui_pitch::PitchCapability c;
        c.available = *available;
        if (!c.available) c.reason = "This engine cannot save a tuned vocal.";
        return c;
    };
    auto c = std::make_unique<PitchPanelController>(capture, capability);
    SessionModel* session = &w.session;
    c->setHasRegion([session] { return session->controller().selection().region != kNoId; });
    PitchTracks tracks;
    tracks.audio = [](int track) { return track < 2; };
    tracks.region_track = [session] { return session->controller().selection().track; };
    tracks.tuned = [tuned] { return *tuned ? std::vector<int>{0} : std::vector<int>{}; };
    tracks.select_tuned = [session](int track) {
        const auto& all = session->controller().snapshot().edit->tracks;
        const model::Playlist* p = active_playlist(all[static_cast<std::size_t>(track)].get());
        return p != nullptr && !p->regions.empty() && session->pickRegion(p->regions.front().id);
    };
    PitchPanelController* raw = c.get();
    QQuickItem* root = w.root();
    tracks.open = [raw, root] { raw->open(root); };
    tracks.notice = [held](const std::string& why) { *held = why; };
    c->setTracks(std::move(tracks));
    w.router.local().install("pitch.edit", ExplainingHandler([raw, root](const CommandContext&,
                                                                         std::string& why) {
                                 if (!raw->canOpen()) {
                                     why = raw->disabledReason().toStdString();
                                     return false;
                                 }
                                 return raw->open(root);
                             }));
    root->setProperty("pitchPanel", QVariant::fromValue(c.get()));
    return c;
}

bool shown(QQuickItem* root, const char* name) {
    QQuickItem* item = named(root, QString::fromLatin1(name));
    return item != nullptr && item->isVisible();
}

// The middle of an item, as the window sees it.
QPoint centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

bool click(Window& w, const char* name, Qt::MouseButton button = Qt::LeftButton) {
    QQuickItem* item = nullptr;
    if (!QTest::qWaitFor([&] {
            item = named(w.root(), QString::fromLatin1(name));
            return item != nullptr && item->isVisible() && item->width() > 0;
        }))
        return false;
    QTest::mouseClick(&w.view, button, Qt::NoModifier, centre(item));
    return true;
}

// A point of the timeline, as the window sees it.
QPoint on_timeline(Window& w, double x, double y) {
    return named(w.root(), QStringLiteral("timeline"))->mapToScene(QPointF(x, y)).toPoint();
}

// Over the first region of `track`.
QPoint over_region(Window& w, int track) {
    const EditController& edit = w.session.controller();
    const auto& all = edit.snapshot().edit->tracks;
    const model::Playlist* p = active_playlist(all[static_cast<std::size_t>(track)].get());
    const auto& view = edit.view();
    return on_timeline(w, view.x_of(p->regions.front().position) + 24,
                       view.y_of_track(track) + view.row_h(track) * 0.6);
}

int tuned_tracks_are_read_from_the_sources() {
    const model::Snapshot s = make_demo_session(3, kRate);
    const model::Playlist* p = active_playlist(s.edit->tracks[1].get());
    CHECK(p != nullptr && !p->regions.empty());
    const std::string path = s.sources->find(p->regions.back().channels[0].source)->path;
    const TunedSource one = [&path](const std::string& src) { return src == path; };
    const TunedSource none = [](const std::string&) { return false; };
    CHECK(tuned_tracks(s, none).empty());
    CHECK(tuned_tracks(s, one) == std::vector<int>{1});
    CHECK(tuned_region(s, 1, kNoId, one) != kNoId);
    CHECK(tuned_region(s, 1, p->regions.back().id, one) == p->regions.back().id);
    CHECK(tuned_region(s, 0, kNoId, one) == kNoId);
    CHECK(tuned_region(s, 99, kNoId, one) == kNoId);
    return 0;
}

int region_menu() {
    Window w(make_demo_session(2, kRate));
    CHECK(w.open(1600, 900));
    bool available = true, tuned = false;
    std::string held;
    auto c = panel_on(w, &available, &tuned, &held);

    // Below the last track: no menu.
    const auto& view = w.session.controller().view();
    QTest::mouseClick(&w.view, Qt::RightButton, Qt::NoModifier,
                      on_timeline(w, 40, view.y_of_track(2) + 40));
    CHECK(!shown(w.root(), "pitchMenu"));

    // An automation lane keeps its own menu.
    w.session.toggleAutolanes(0);
    QTest::mouseClick(&w.view, Qt::RightButton, Qt::NoModifier,
                      on_timeline(w, 40, view.y_of_autolane(0, 0) + view.autolane_height / 2));
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "automationLaneScaleMenu"); }));
    CHECK(!shown(w.root(), "pitchMenu"));
    w.key(Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&] { return !shown(w.root(), "automationLaneScaleMenu"); }));
    w.session.toggleAutolanes(0);

    QTest::mouseClick(&w.view, Qt::RightButton, Qt::NoModifier, over_region(w, 1));
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "pitchMenu"); }));
    CHECK(w.session.controller().selection().track == 1);
    CHECK(w.session.controller().selection().region != kNoId);
    CHECK(!shown(w.root(), "pitchMenuWhy") && !shown(w.root(), "pitchMenuMix"));
    CHECK(click(w, "pitchMenuOpen"));
    CHECK(c->panel() != nullptr && c->panel()->isVisible());
    QMetaObject::invokeMethod(c->panel(), "close");

    // Greyed, with the engine's reason; a click on it opens nothing.
    available = false;
    QTest::mouseClick(&w.view, Qt::RightButton, Qt::NoModifier, over_region(w, 0));
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "pitchMenuWhy"); }));
    CHECK(named(w.root(), "pitchMenuWhy")->property("text").toString().contains("tuned vocal"));
    CHECK(click(w, "pitchMenuOpen"));
    CHECK(shown(w.root(), "pitchMenu") && !c->panel()->isVisible());
    w.key(Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&] { return !shown(w.root(), "pitchMenu"); }));

    // The clip commands come first, and one acts on the clip under the pointer.
    const auto clips = [&w] {
        return active_playlist(w.doc.snapshot().edit->tracks[0].get())->regions.size();
    };
    const std::size_t before = clips();
    QTest::mouseClick(&w.view, Qt::RightButton, Qt::NoModifier, over_region(w, 0));
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "clipMenuSeparate"); }));
    CHECK(shown(w.root(), "clipMenuGain") && shown(w.root(), "clipMenuLoop"));
    CHECK(click(w, "clipMenuClear"));
    CHECK(QTest::qWaitFor([&] { return !shown(w.root(), "pitchMenu"); }));
    CHECK(clips() + 1 == before);
    return 0;
}

int insert_menu_and_marker() {
    Window w(make_demo_session(2, kRate));
    CHECK(w.open(1600, 900));
    // The strips draw their insert rows, and so the marker, only with a model.
    InsertModel inserts{w.doc, w.session};
    w.root()->setProperty("inserts", QVariant::fromValue(&inserts));
    bool available = true, tuned = false;
    std::string held;
    auto c = panel_on(w, &available, &tuned, &held);
    CHECK(!c->offeredFor(2) && c->offeredFor(0));
    QQuickItem* mix = named(w.root(), QStringLiteral("mixWindow"));
    CHECK(mix != nullptr);
    w.session.setWindow(QStringLiteral("mix"));
    QQuickItem* menu = named(w.root(), QStringLiteral("insertMenu"));
    CHECK(menu != nullptr);
    const auto open_slot = [menu] {
        return QMetaObject::invokeMethod(menu, "show", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0),
                                         Q_ARG(QVariant, 40.0), Q_ARG(QVariant, 80.0));
    };

    // Opened past the bottom edge, the whole menu is still inside the window.
    CHECK(QMetaObject::invokeMethod(menu, "show", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0),
                                    Q_ARG(QVariant, 40.0), Q_ARG(QVariant, 5000.0)));
    CHECK(menu->height() > 40 && menu->y() + menu->height() <= mix->height());
    menu->setVisible(false);

    // No region of this track selected: there, greyed, and it says why.
    CHECK(open_slot());
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "insertMenuPitchWhy"); }));
    CHECK(named(w.root(), "insertMenuPitchWhy")->property("text").toString() ==
          "Select a region on this track to edit its pitch");
    CHECK(click(w, "insertMenuPitch"));
    CHECK(menu->isVisible() && c->panel() == nullptr);

    // A region of the other track does not count.
    const auto& tracks = w.session.controller().snapshot().edit->tracks;
    CHECK(w.session.pickRegion(active_playlist(tracks[1].get())->regions.front().id));
    CHECK(!c->disabledReasonFor(0).isEmpty() && c->disabledReasonFor(1).isEmpty());

    CHECK(w.session.pickRegion(active_playlist(tracks[0].get())->regions.front().id));
    CHECK(open_slot());
    CHECK(!shown(w.root(), "insertMenuPitchWhy"));
    CHECK(click(w, "insertMenuPitch"));
    CHECK(!menu->isVisible() && c->panel() != nullptr && c->panel()->isVisible());
    QMetaObject::invokeMethod(c->panel(), "close");

    // The marker shows only on a track with edits, and reopens the editor.
    CHECK(!shown(w.root(), "pitchMarker0"));
    tuned = true;
    c->refreshTunedTracks();
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "pitchMarker0"); }));
    CHECK(!shown(w.root(), "pitchMarker1"));
    CHECK(click(w, "pitchMarker0"));
    CHECK(c->panel()->isVisible() && held.empty());
    CHECK(w.session.controller().selection().track == 0);
    QMetaObject::invokeMethod(c->panel(), "close");

    // Where it cannot open, the refusal is held.
    available = false;
    CHECK(click(w, "pitchMarker0"));
    CHECK(!held.empty() && !c->panel()->isVisible());
    return 0;
}

// The real hookup from here on: the engine states pitch.tune, so the region
// menu's aim and the tuned-source cache are the window's own.
std::unique_ptr<PitchPanelController> attach(Window& w) {
    w.engine.set_capabilities({api::kCapabilityPitchTune});
    return attach_pitch_panel(w.root(), w.session, w.model, w.router.local());
}

const model::Region& first_region(Window& w, int track) {
    const auto& all = w.session.controller().snapshot().edit->tracks;
    return active_playlist(all[static_cast<std::size_t>(track)].get())->regions.front();
}

// A right-click on a region the selection already holds keeps the selection,
// and the menu still acts on the region under the pointer.
int right_click_keeps_the_selection() {
    Window w(make_demo_session(2, kRate));
    CHECK(w.open(1600, 900));
    auto panel = attach(w);
    CHECK(panel->available());
    EditController& edit = w.session.controller();
    const model::Region a = first_region(w, 0);

    // A time range over both tracks.
    edit.select_range(0, a.position, a.end(), 2);
    const Selection range = edit.selection();
    QTest::mouseClick(&w.view, Qt::RightButton, Qt::NoModifier, over_region(w, 0));
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "pitchMenu"); }));
    CHECK(edit.selection().region == kNoId && edit.selection().start == range.start);
    CHECK(edit.selection().end == range.end && edit.selection().tracks == 2);
    CHECK(!shown(w.root(), "pitchMenuWhy"));
    w.key(Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&] { return !shown(w.root(), "pitchMenu"); }));
    CHECK(!panel->disabledReasonFor(0).isEmpty());  // the aim ended with the menu

    // Two picked clips, the last one the primary.
    CHECK(w.session.pickRegion(a.id));
    QTest::mouseClick(&w.view, Qt::LeftButton, Qt::ShiftModifier, over_region(w, 1));
    CHECK(edit.selection().objects.size() == 2 && edit.selection().region != a.id);
    const Selection picks = edit.selection();
    QTest::mouseClick(&w.view, Qt::RightButton, Qt::NoModifier, over_region(w, 0));
    CHECK(QTest::qWaitFor([&] { return shown(w.root(), "pitchMenu"); }));
    CHECK(edit.selection().objects == picks.objects && edit.selection().region == picks.region);
    CHECK(!shown(w.root(), "pitchMenuWhy"));
    return 0;
}

// The engine names a session's folder after the session has opened, and two
// sessions have takes of the same name: the marker follows the folder.
int marker_follows_the_folder() {
    Window w(make_demo_session(2, kRate));
    CHECK(w.open(1600, 900));
    QTemporaryDir plain, tuned;
    CHECK(plain.isValid() && tuned.isValid());
    const model::Snapshot& s = w.session.controller().snapshot();
    const std::string take = s.sources->find(first_region(w, 0).channels[0].source)->path;
    const QString list = tuned.filePath(QString::fromStdString(ui_pitch::edit_list_name(take)));
    CHECK(QDir().mkpath(QFileInfo(list).absolutePath()));
    QFile file(list);
    CHECK(file.open(QIODevice::WriteOnly));
    file.close();

    auto panel = attach(w);
    w.session.setEngineFolder(plain.path());
    CHECK(panel->tunedTracks().isEmpty());
    emit w.session.sessionOpened();  // the old folder is still the one named
    CHECK(panel->tunedTracks().isEmpty());
    w.session.setEngineFolder(tuned.path());
    CHECK(panel->tunedTracks() == QVariantList{0});
    w.session.setEngineFolder(plain.path());
    CHECK(panel->tunedTracks().isEmpty());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (tuned_tracks_are_read_from_the_sources()) return 1;
    if (region_menu()) return 1;
    if (insert_menu_and_marker()) return 1;
    if (right_click_keeps_the_selection()) return 1;
    if (marker_follows_the_folder()) return 1;
    std::printf("ui pitch access: ok\n");
    return 0;
}
