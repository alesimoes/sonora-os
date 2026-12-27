// SPDX-License-Identifier: GPL-3.0-or-later
//
// The New Tracks dialog and the confirmed multi-delete (ADR-0274): the row
// spec and its refusals, the input rule (free channels, stereo pairs, a
// device that runs out), rows as one undo step, aux inputs as buses, name
// prefixes, the per-input action, a range delete that keeps its clips on
// undo and asks first, then the dialog in the real QML.
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "key_router.h"
#include "new_tracks_spec.h"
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

std::vector<std::string> names(const TimelineDocument& d) {
    std::vector<std::string> out;
    for (const auto& t : d.snapshot().edit->tracks) out.push_back(t->name);
    return out;
}

std::vector<std::uint16_t> inputs_of(const TimelineDocument& d, std::size_t row) {
    const Snapshot& s = d.snapshot();
    return s.mix.find(s.edit->tracks[row]->id)->input;
}

std::size_t clips(const TimelineDocument& d) {
    std::size_t n = 0;
    for (const auto& t : d.snapshot().edit->tracks) {
        for (const auto& p : t->playlists) n += p->regions.size();
    }
    return n;
}

using Inputs = std::vector<std::uint16_t>;

int test_spec() {
    NewTracksSpec s;
    std::string why;
    CHECK(parse_new_tracks_spec("3", s, why));
    CHECK(s.rows.size() == 1 && s.rows[0].count == 3 && !s.rows[0].stereo && !s.rows[0].aux);
    CHECK(s.assign && s.prefix.empty());
    CHECK(parse_new_tracks_spec("5:mono:audio,2:stereo:audio;Drums;1", s, why));
    CHECK(s.rows.size() == 2 && s.rows[1].count == 2 && s.rows[1].stereo && s.total() == 7);
    CHECK(s.prefix == "Drums" && s.assign);
    CHECK(parse_new_tracks_spec("1:stereo:aux;;0", s, why));
    CHECK(s.rows[0].aux && !s.assign);

    CHECK(parse_new_tracks_spec("2:stereo:audio:b12:Tom Toms", s, why));
    CHECK(s.rows[0].output == "b12" && s.rows[0].name == "Tom Toms");
    CHECK(parse_new_tracks_spec("2:mono:audio:new:", s, why) && s.rows[0].output == "new" && s.rows[0].name.empty());
    CHECK(!parse_new_tracks_spec("2:mono:audio:bus3", s, why) && why.find("not an output") != std::string::npos);
    CHECK(!parse_new_tracks_spec("1:mono:audio:master:a:b", s, why));
    CHECK(parse_new_tracks_spec("2:stereo:audio:master:Keys:i6", s, why) && s.rows[0].input == 6);
    CHECK(parse_new_tracks_spec("2:stereo:audio:master:Keys:auto", s, why) && s.rows[0].input == -1);
    CHECK(parse_new_tracks_spec("2:stereo:audio:master::i14", s, why) && !check_new_tracks_inputs(s, 16, why));
    CHECK(why.find("the device has 16") != std::string::npos && check_new_tracks_inputs(s, 0, why));
    CHECK(!parse_new_tracks_spec("1:mono:audio:master::x3", s, why) && why.find("not an input") != std::string::npos);
    CHECK(!parse_new_tracks_spec("x:mono:audio", s, why) && why.find("not a number of tracks") != std::string::npos);
    CHECK(!parse_new_tracks_spec("two", s, why) && why.find("not a number of tracks") != std::string::npos);
    CHECK(!parse_new_tracks_spec("0", s, why) && why.find("1 to 255") != std::string::npos);
    CHECK(!parse_new_tracks_spec("256", s, why));
    CHECK(!parse_new_tracks_spec("200:mono:audio,100:mono:audio", s, why));
    CHECK(!parse_new_tracks_spec("1:mono:master", s, why) && why.find("one Master") != std::string::npos);
    CHECK(!parse_new_tracks_spec("1:wide:audio", s, why));
    CHECK(!parse_new_tracks_spec("1:mono:midi", s, why));
    CHECK(!parse_new_tracks_spec("1;a;1;b", s, why));
    CHECK(!parse_new_tracks_spec("1:mono:audio;;2", s, why));
    CHECK(!parse_new_tracks_spec("", s, why));
    CHECK(!parse_new_tracks_spec("2,", s, why));

    // The input rule: mono takes the lowest free, stereo the next free pair
    // (odd-aligned when the device has room, else the first free pair).
    InputPool pool({0}, 0);
    CHECK(pool.take(1) == Inputs{1});
    CHECK(pool.take(2) == (Inputs{2, 3}));
    CHECK(pool.take(2) == (Inputs{4, 5}));
    InputPool tight({0}, 3);
    CHECK(tight.take(2) == (Inputs{1, 2}) && tight.overflow() == 0);
    CHECK(tight.take(1) == Inputs{3} && tight.overflow() == 1);
    return 0;
}

int test_rows() {
    // Three tracks on inputs 0, 1 and 2.
    ModelDocument doc(make_demo_session(3, kRate));
    EditController c(doc);
    std::string why;
    const std::vector<std::string> start = names(doc);
    NewTracksSpec spec;
    CHECK(parse_new_tracks_spec("5:mono:audio,2:stereo:audio", spec, why));
    c.select_track(0);
    CHECK(c.new_tracks(spec, 0, why));
    CHECK(doc.snapshot().edit->tracks.size() == 10);
    // Below the selection, in row order, and the first one selected.
    CHECK(c.selection().track == 1);
    for (std::size_t i = 1; i <= 5; ++i) {
        CHECK(doc.snapshot().edit->tracks[i]->channels == 1);
        CHECK(inputs_of(doc, i) == Inputs{static_cast<std::uint16_t>(i + 2)});
    }
    CHECK(doc.snapshot().edit->tracks[6]->channels == 2 && inputs_of(doc, 6) == (Inputs{8, 9}));
    CHECK(doc.snapshot().edit->tracks[7]->channels == 2 && inputs_of(doc, 7) == (Inputs{10, 11}));
    CHECK(names(doc)[8] == start[1] && names(doc)[1] == "Audio 1" && names(doc)[7] == "Audio 7");
    // One step takes them all back.
    CHECK(doc.undo_label() == "New Tracks");
    CHECK(c.undo(why));
    CHECK(names(doc) == start);

    // Assign off: everything on the first inputs, as nothing is claimed.
    CHECK(parse_new_tracks_spec("1:mono:audio,1:stereo:audio;;0", spec, why));
    c.select_track(2);
    CHECK(c.new_tracks(spec, 0, why));
    CHECK(inputs_of(doc, 3) == Inputs{0} && inputs_of(doc, 4) == (Inputs{0, 1}));
    CHECK(c.undo(why));

    // Aux inputs are buses at the end of the aux order, in the same step.
    const std::size_t buses = doc.snapshot().edit->buses.size();
    CHECK(parse_new_tracks_spec("2:mono:audio,2:stereo:aux", spec, why));
    c.select_track(0);
    CHECK(c.new_tracks(spec, 0, why));
    CHECK(doc.snapshot().edit->tracks.size() == 5 && doc.snapshot().edit->buses.size() == buses + 2);
    CHECK(doc.snapshot().edit->buses.back().name == "Aux 2");
    CHECK(c.undo(why));
    CHECK(doc.snapshot().edit->tracks.size() == 3 && doc.snapshot().edit->buses.size() == buses);

    // A prefix numbers the names; a lone track is just the prefix, and a
    // second one does not take its name twice.
    CHECK(parse_new_tracks_spec("3:mono:audio;Kick;1", spec, why));
    CHECK(c.new_tracks(spec, 0, why));
    CHECK(names(doc)[2] == "Kick 1" && names(doc)[3] == "Kick 2" && names(doc)[4] == "Kick 3");
    CHECK(c.undo(why));
    CHECK(parse_new_tracks_spec("1:mono:audio;Kick;1", spec, why));
    CHECK(c.new_tracks(spec, 0, why) && c.new_tracks(spec, 0, why));
    CHECK(names(doc)[3] == "Kick" || names(doc)[3] == "Kick 1");
    CHECK(c.undo(why) && c.undo(why));

    // A device that runs out: the tracks are made, and the note says how many.
    std::string note;
    CHECK(parse_new_tracks_spec("3:mono:audio", spec, why));
    CHECK(c.new_tracks(spec, 4, why, &note));
    CHECK(note.find("2 new tracks") != std::string::npos && note.find("has 4") != std::string::npos);
    CHECK(c.undo(why));
    // A device with room for all of them says nothing.
    note.clear();
    CHECK(c.new_tracks(spec, 10, why, &note) && note.empty());
    CHECK(c.undo(why));

    // Per-row names and outputs: a new aux input for the row, the Master for
    // the next, and an aux input the session has for the third.
    const std::size_t had = doc.snapshot().edit->buses.size();
    CHECK(c.new_tracks_outputs().size() == had + 1 && c.new_tracks_outputs()[0].second == "master");
    CHECK(parse_new_tracks_spec("2:mono:audio:new:Tom,1:stereo:audio:master:Room", spec, why));
    c.select_track(0);
    CHECK(c.new_tracks(spec, 0, why));
    const auto& made = doc.snapshot().edit->tracks;
    CHECK(made.size() == 6 && made[1]->name == "Tom 1" && made[2]->name == "Tom 2" && made[3]->name == "Room");
    CHECK(doc.snapshot().edit->buses.size() == had + 1);
    const Id fresh = doc.snapshot().edit->buses.back().id;
    CHECK(made[1]->output == fresh && made[2]->output == fresh && made[3]->output == kMasterOutput);
    CHECK(doc.snapshot().edit->buses.back().name == "Aux 1");
    CHECK(c.undo(why));
    CHECK(doc.snapshot().edit->tracks.size() == 3 && doc.snapshot().edit->buses.size() == had);
    // An existing aux input by id; a gone one refuses the whole request.
    CHECK(parse_new_tracks_spec("1:mono:aux", spec, why) && c.new_tracks(spec, 0, why));
    const Id aux = doc.snapshot().edit->buses.back().id;
    CHECK(parse_new_tracks_spec("3:mono:audio:b" + std::to_string(aux), spec, why));
    CHECK(c.new_tracks(spec, 0, why));
    int on_aux = 0;
    for (const auto& t : doc.snapshot().edit->tracks) on_aux += t->output == aux ? 1 : 0;
    CHECK(on_aux == 3 && c.undo(why) && c.undo(why));
    CHECK(parse_new_tracks_spec("1:mono:audio:b99999", spec, why));
    CHECK(!c.new_tracks(spec, 0, why) && why.find("is gone") != std::string::npos);
    CHECK(doc.snapshot().edit->tracks.size() == 3);
    // The dialog's input column: the first input of each row.
    CHECK(parse_new_tracks_spec("2:mono:audio,1:stereo:audio,1:mono:aux", spec, why));
    const std::vector<std::string> shown = c.new_tracks_inputs(spec, 0);
    CHECK(shown.size() == 3 && shown[0] == "In 4…" && shown[1] == "In 7-8" && shown[2].rfind("Bus ", 0) == 0);

    // The old count still works, and refuses 0 and 256.
    CHECK(c.new_tracks(2, why));
    CHECK(c.undo(why));
    CHECK(!c.new_tracks(0, why) && !c.new_tracks(256, why));
    return 0;
}

int test_per_input() {
    // A session made on onboard audio: two tracks; the device has 10 inputs.
    ModelDocument doc(make_demo_session(2, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    int capture = 10;
    session.selectTrack(1);   // the new tracks go below the last
    session.setCaptureChannels([&capture]() { return capture; });
    CHECK(session.captureChannels() == 10 && session.freeInputCount() == 8);

    // Picking a device offers; it makes nothing.
    QSignalSpy offered(&session, &SessionModel::inputOfferChanged);
    session.offerInputs();
    CHECK(session.inputOffer() == 8 && offered.size() == 1 && doc.snapshot().edit->tracks.size() == 2);

    CommandContext ctx;
    ctx.argument = "8:mono:audio;;1";
    std::string why;
    CHECK(local.dispatch("track.new", ctx, why) == DispatchResult::Ok);
    CHECK(doc.snapshot().edit->tracks.size() == 10);
    for (std::size_t i = 2; i < 10; ++i) CHECK(inputs_of(doc, i) == Inputs{static_cast<std::uint16_t>(i)});
    CHECK(session.freeInputCount() == 0 && session.inputOffer() == 0);

    // Nothing free: nothing is offered.
    session.offerInputs();
    CHECK(session.inputOffer() == 0);
    // Not known: nothing is offered and the action has nothing to size by.
    capture = 0;
    CHECK(session.freeInputCount() == 0);
    // A session that opens drops an offer still held.
    capture = 12;
    session.offerInputs();
    CHECK(session.inputOffer() == 2);
    emit session.sessionOpened();
    CHECK(session.inputOffer() == 0);
    return 0;
}

int test_delete() {
    ModelDocument doc(make_demo_session(4, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    EditController& c = session.controller();
    std::string why;
    const std::vector<std::string> start = names(doc);
    const std::size_t all = clips(doc);
    CHECK(all > 0);

    const TracksAtRisk risk = c.delete_risk(1, 3);
    CHECK(risk.tracks == 3 && risk.clips > 0);

    // Three selected tracks: one prompt, nothing deleted until confirmed.
    c.select_range(1, 0, 0, 3);
    QSignalSpy asked(&session, &SessionModel::deleteTracksRequested);
    CommandContext ctx;
    CHECK(local.dispatch("track.delete", ctx, why) == DispatchResult::Ok);
    CHECK(asked.size() == 1 && doc.snapshot().edit->tracks.size() == 4);
    CHECK(asked.at(0).at(1).toString().startsWith(QStringLiteral("Delete 3 tracks and their ")));
    CHECK(asked.at(0).at(1).toString().endsWith(QStringLiteral("clips? Undo restores them.")));

    ctx.argument = "confirmed";
    CHECK(local.dispatch("track.delete", ctx, why) == DispatchResult::Ok);
    CHECK(names(doc) == std::vector<std::string>{start[0]});
    CHECK(doc.undo_label() == "Delete Tracks");
    // One undo restores the tracks and their clips.
    CHECK(c.undo(why));
    CHECK(names(doc) == start && clips(doc) == all);

    // A range spread by an Edit group asks for, and deletes, its own track only.
    CHECK(c.group_track_list({1, 2}, "Kit", kGroupEdit, -1, why));
    c.select_range(2, 0, kRate);
    CHECK(c.selected_tracks().size() == 2);
    ctx.argument.clear();
    CHECK(local.dispatch("track.delete", ctx, why) == DispatchResult::Ok);
    CHECK(asked.size() == 2 && asked.at(1).at(0).toInt() == 2);
    CHECK(asked.at(1).at(1).toString().startsWith(QStringLiteral("Delete 1 track and ")));
    ctx.argument = "confirmed";
    CHECK(local.dispatch("track.delete", ctx, why) == DispatchResult::Ok);
    CHECK(names(doc) == (std::vector<std::string>{start[0], start[1], start[3]}));
    CHECK(c.undo(why) && c.undo(why) && names(doc) == start);

    // A single track with clips asks too; an empty one goes at once.
    c.select_track(0);
    ctx.argument.clear();
    CHECK(local.dispatch("track.delete", ctx, why) == DispatchResult::Ok);
    CHECK(asked.size() == 3 && doc.snapshot().edit->tracks.size() == 4);
    ModelDocument empty(make_empty_session(3, kRate));
    SessionModel plain(empty, peaks, true);
    CommandRegistry plain_local;
    plain.installCommands(plain_local);
    plain.controller().select_track(1);
    QSignalSpy plain_asked(&plain, &SessionModel::deleteTracksRequested);
    CHECK(plain_local.dispatch("track.delete", ctx, why) == DispatchResult::Ok);
    CHECK(plain_asked.isEmpty() && empty.snapshot().edit->tracks.size() == 2);
    return 0;
}

// --- the dialog in the real QML ----------------------------------------------

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QVariantMap row(const char* count) {
    return QVariantMap{{"count", count}, {"stereo", false}, {"aux", false}, {"output", "master"}, {"name", ""}};
}

void click(QQuickView& view, QQuickItem* item) {
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

// The Out list is sectioned (Output, Bus, Main), so an entry is found by token.
int choice_of(QQuickItem* panel, const char* token) {
    const QVariantList outs = panel->property("outputs").toList();
    for (int i = 0; i < outs.size(); ++i) {
        if (outs[i].toMap().value("token").toString() == QLatin1String(token)) return i;
    }
    return -1;
}

void key(QQuickView& view, int k) { QTest::keyClick(&view, static_cast<Qt::Key>(k)); }

int test_window() {
    KeyMap map;
    std::string err;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    test::RecordingAdapter engine(16, api::testing::FakeEngine::engine_commands());
    ModelDocument doc(make_demo_session(3, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.setSelection([&session]() { return session.selectedTrackForCommands(); });
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    std::vector<bool> armed(16, false);
    session.setEngineTracks([&armed]() { return armed; }, []() { return 16; });
    session.setCaptureChannels([]() { return 10; });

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

    session.selectTrack(0);
    model.invoke(QStringLiteral("track.new"), -1);
    QQuickItem* panel = named(root, QStringLiteral("newTracksPanel"));
    CHECK(panel != nullptr && panel->isVisible());
    // The device has room for 7 more mono tracks, and the action says so.
    CHECK(named(root, QStringLiteral("newTracksPerInput"))->isVisible());

    // Two rows: 2 mono (the typed count), then + copies it, made stereo.
    key(view, Qt::Key_2);
    click(view, named(root, QStringLiteral("newTracksAdd")));
    CHECK(named(root, QStringLiteral("newTracksCount1")) != nullptr);
    click(view, named(root, QStringLiteral("newTracksWidth1")));
    CHECK(panel->property("spec").toString() == QStringLiteral("2:mono:audio:master::auto,2:stereo:audio:master::auto;;1"));
    // Remove is disabled at one row, and the aux row says why it is not a track.
    click(view, named(root, QStringLiteral("newTracksType1")));
    CHECK(panel->property("spec").toString() == QStringLiteral("2:mono:audio:master::auto,2:stereo:aux:master::auto;;1"));
    // The greyed Aux Output still reads the Master, and says why it is greyed.
    CHECK(named(root, QStringLiteral("newTracksWhy")) != nullptr);
    CHECK(named(root, QStringLiteral("newTracksOutput1"))->property("current").toInt() == choice_of(panel, "master"));
    CHECK(named(root, QStringLiteral("newTracksCreate"))->height() >= 28);
    click(view, named(root, QStringLiteral("newTracksType1")));

    // The output column offers the Master, then each aux input, then a new one.
    QQuickItem* out = named(root, QStringLiteral("newTracksOutput0"));
    CHECK(out != nullptr);
    // A click opens the list (a device lists 30 outputs and more); a choice picks.
    click(view, out);
    QQuickItem* list = named(root, QStringLiteral("newTracksOutputList"));
    CHECK(list != nullptr && list->isVisible());
    click(view, named(root, QStringLiteral("newTracksOutputChoice") + QString::number(choice_of(panel, "new"))));
    CHECK(panel->property("spec").toString().contains(QStringLiteral(":new:")));
    CHECK(!list->isVisible());
    click(view, out);
    click(view, named(root, QStringLiteral("newTracksOutputChoice") + QString::number(choice_of(panel, "master"))));
    CHECK(panel->property("spec").toString().contains(QStringLiteral(":master:")));
    // A name per row.
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      named(root, QStringLiteral("newTracksName0"))->mapToScene(QPointF(10, 10)).toPoint());
    for (const char ch : {'K','i','c','k'}) QTest::keyClick(&view, ch);
    CHECK(panel->property("spec").toString().startsWith(QStringLiteral("2:mono:audio:master:Kick:auto,")));
    // The input column reads where each row would land.
    CHECK(named(root, QStringLiteral("newTracksInput0"))->property("text").toString() == QStringLiteral("In 4…"));
    // At 100% and 200% the picture shows no overlap; SONORA_NTD_PNG saves it.
    if (const QByteArray png = qgetenv("SONORA_NTD_PNG"); !png.isEmpty()) view.grabWindow().save(QString::fromLocal8Bit(png));

    // A row it cannot read is shown, held, and Create refuses.
    panel->setProperty("rows", QVariantList{row("x")});
    CHECK(named(root, QStringLiteral("newTracksProblem"))->isVisible());
    key(view, Qt::Key_Return);
    CHECK(panel->isVisible() && doc.snapshot().edit->tracks.size() == 3);

    // The per-input button replaces the rows; Create makes them all.
    click(view, named(root, QStringLiteral("newTracksPerInput")));
    CHECK(panel->property("spec").toString() == QStringLiteral("7:mono:audio:master::auto;;1"));
    click(view, named(root, QStringLiteral("newTracksCreate")));
    CHECK(!panel->isVisible());
    CHECK(doc.snapshot().edit->tracks.size() == 10);

    // Reopened: the rows are kept; Return in the focused count creates.
    model.invoke(QStringLiteral("track.new"), -1);
    CHECK(panel->isVisible());
    panel->setProperty("rows", QVariantList{row("1")});
    key(view, Qt::Key_Return);
    CHECK(!panel->isVisible() && doc.snapshot().edit->tracks.size() == 11);

    // Esc cancels with nothing made.
    model.invoke(QStringLiteral("track.new"), -1);
    CHECK(panel->isVisible());
    key(view, Qt::Key_Escape);
    CHECK(!panel->isVisible() && doc.snapshot().edit->tracks.size() == 11);

    // Delete on a track with clips asks in the window; Esc keeps it, Return deletes.
    session.selectTrack(0);
    model.invoke(QStringLiteral("track.delete"), -1);
    QQuickItem* confirm = named(root, QStringLiteral("deleteTracksPanel"));
    CHECK(confirm != nullptr && confirm->isVisible() && doc.snapshot().edit->tracks.size() == 11);
    key(view, Qt::Key_Escape);
    CHECK(!confirm->isVisible() && doc.snapshot().edit->tracks.size() == 11);
    model.invoke(QStringLiteral("track.delete"), -1);
    CHECK(confirm->isVisible());
    key(view, Qt::Key_Return);
    CHECK(!confirm->isVisible() && doc.snapshot().edit->tracks.size() == 10);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (test_spec() || test_rows() || test_per_input() || test_delete() || test_window()) return 1;
    std::printf("ui new tracks: ok\n");
    return 0;
}
