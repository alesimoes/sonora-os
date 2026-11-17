// SPDX-License-Identifier: GPL-3.0-or-later
//
// Selecting tracks by their names and dragging them, as Pro Tools does:
//
//   - a click selects one track, Shift-click a run, Ctrl-click adds or
//     takes one away, so a set that is not one run can be selected;
//   - a group that links selection selects all its members on a click;
//   - group.new without a name asks for the New Group dialog on two or more
//     selected tracks and refuses, held, on fewer; createGroup groups the
//     picked tracks, colours them, as one undo step;
//   - a name drag moves the selected tracks together (or the dragged one
//     alone), one ReorderTracks, and they stay selected.
#include <QGuiApplication>
#include <QSignalSpy>
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "session_model.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                                     \
    do {                                                                                \
        if (!(cond)) {                                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            return 1;                                                                   \
        }                                                                               \
    } while (0)

namespace {

using V = std::vector<int>;

int clicks() {
    ModelDocument doc(make_empty_session(6, 48000));
    EditController c(doc);
    c.click_track(1, false, false);
    CHECK(c.selected_tracks() == V({1}));
    c.click_track(3, true, false);
    CHECK(c.selected_tracks() == V({1, 2, 3}));
    c.click_track(5, false, true);
    CHECK(c.selected_tracks() == V({1, 2, 3, 5}));
    c.click_track(2, false, true);
    CHECK(c.selected_tracks() == V({1, 3, 5}));
    // Shift from a picked set extends over the whole span.
    c.click_track(0, true, false);
    CHECK(c.selected_tracks() == V({0, 1, 2, 3, 4, 5}));
    c.click_track(4, false, false);
    CHECK(c.selected_tracks() == V({4}));
    c.click_track(4, false, true);
    CHECK(c.selected_tracks().empty());
    // Another selection gesture replaces the picks.
    c.click_track(0, false, true);
    c.click_track(2, false, true);
    CHECK(c.selected_tracks() == V({0, 2}));
    c.select_range(3, 0, 100, 2);
    CHECK(c.selected_tracks() == V({3, 4}));

    // A group linking selection: a click on one member selects them all.
    std::string why;
    CHECK(c.group_track_list({1, 4}, "Pair", model::kGroupSelection | model::kGroupEdit, -1, why));
    c.click_track(4, false, false);
    CHECK(c.selected_tracks() == V({1, 4}));
    std::printf("  clicks: ok\n");
    return 0;
}

int group_dialog() {
    ModelDocument doc(make_empty_session(5, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel session(doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    QSignalSpy asked(&session, &SessionModel::groupDialogRequested);
    QSignalSpy held(&session, &SessionModel::heldNotice);
    std::string why;
    CommandContext none;

    session.clickTrack(1, 0);
    CHECK(local.dispatch("group.new", none, why) == DispatchResult::Failed);
    CHECK(held.count() == 1 && asked.count() == 0);
    // Each pick is news to the headers, though the first track stays put.
    QSignalSpy changed(&session, &SessionModel::selectionChanged);
    session.clickTrack(3, Qt::ControlModifier);
    session.clickTrack(4, Qt::ControlModifier);
    CHECK(changed.count() == 2);
    CHECK(session.selectedTracks() == QList<int>({1, 3, 4}));
    CHECK(local.dispatch("group.new", none, why) == DispatchResult::Ok);
    CHECK(asked.count() == 1 && asked.at(0).at(1).toInt() == 3);
    CHECK(doc.snapshot().edit->groups.empty());

    CHECK(session.createGroup(QStringLiteral("Vox"), QStringLiteral("mix"),
                              {QStringLiteral("volume"), QStringLiteral("mute")}, 6));
    const auto& g = doc.snapshot().edit->groups;
    CHECK(g.size() == 1 && g[0].name == "Vox" && g[0].members.size() == 3);
    CHECK(g[0].attrs == (model::kGroupVolume | model::kGroupMute));
    const auto& t = doc.snapshot().edit->tracks;
    CHECK(t[1]->colour == 6 && t[3]->colour == 6 && t[4]->colour == 6 && t[2]->colour != 6);
    // One undo takes the group and the colours back together.
    CHECK(session.controller().undo(why));
    CHECK(doc.snapshot().edit->groups.empty() && doc.snapshot().edit->tracks[1]->colour != 6);

    // Edit kind links edit and selection only, whatever mix boxes were left on.
    CHECK(session.createGroup(QString(), QStringLiteral("edit"),
                              {QStringLiteral("volume"), QStringLiteral("selection")}, -1));
    CHECK(doc.snapshot().edit->groups[0].attrs == (model::kGroupEdit | model::kGroupSelection));
    CHECK(session.groupList().size() == 1);
    CHECK(session.groupList()[0].toMap()[QStringLiteral("kind")].toString() == QStringLiteral("Edit"));
    std::printf("  group dialog: ok\n");
    return 0;
}

std::vector<model::Id> ids(const ModelDocument& d) { return model::track_order(*d.snapshot().edit); }

int drag() {
    ModelDocument doc(make_empty_session(5, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel session(doc, peaks, true);
    const auto before = ids(doc);
    // Tracks 0 and 2, picked, dropped at the bottom: they go together, in order.
    session.clickTrack(0, 0);
    session.clickTrack(2, Qt::ControlModifier);
    CHECK(session.dropTracks(2, 5));
    auto now = ids(doc);
    CHECK(now == std::vector<model::Id>({before[1], before[3], before[4], before[0], before[2]}));
    CHECK(session.selectedTracks() == QList<int>({3, 4}));
    // A track not in the selection moves alone, to the top.
    CHECK(session.dropTracks(2, 0));
    now = ids(doc);
    CHECK(now == std::vector<model::Id>({before[4], before[1], before[3], before[0], before[2]}));
    CHECK(session.selectedTracks() == QList<int>({0}));
    // Dropped where it already is: nothing changes, no undo step.
    const auto rev = doc.revision();
    CHECK(session.dropTracks(0, 1) && doc.revision() == rev);
    std::string why;
    CHECK(session.controller().undo(why));
    CHECK(ids(doc) == std::vector<model::Id>({before[1], before[3], before[4], before[0], before[2]}));
    std::printf("  drag: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (clicks() != 0) return 1;
    if (group_dialog() != 0) return 1;
    if (drag() != 0) return 1;
    std::printf("ui track selection: all checks passed\n");
    return 0;
}
