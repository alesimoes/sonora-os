// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track commands on a selection that is not one run: one rule says which
// tracks they act on (a target outside the selection acts alone), Mute and
// Solo spread one state, Duplicate and Colour are one undo step, Hide keeps an
// armed track and says so, Bounce Tracks opens on the Tracks source.
#include <QGuiApplication>
#include <cstdio>

#include "track_menu_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

namespace {

int colour_and_duplicate() {
    TrackMenuRig r(4, true);
    std::string why;
    std::uint8_t was[4];
    for (int i = 0; i < 4; ++i) was[i] = r.track(i).colour;
    for (int i = 0; i < 4; ++i) CHECK(was[i] != 4 && was[i] != 6);
    r.select({0, 2});
    r.shell.invokeWith(QStringLiteral("track.colour"), -1, QStringLiteral("5"));
    CHECK(r.track(0).colour == 4 && r.track(2).colour == 4);
    CHECK(r.track(1).colour == was[1] && r.track(3).colour == was[3]);
    CHECK(r.session.undoText() == QStringLiteral("Undo Colour Tracks"));
    CHECK(r.session.controller().undo(why));
    for (int i = 0; i < 4; ++i) CHECK(r.track(i).colour == was[i]);

    // A target outside the selection acts on that track alone.
    r.shell.invokeWith(QStringLiteral("track.colour"), 1, QStringLiteral("7"));
    CHECK(r.track(1).colour == 6);
    CHECK(r.track(0).colour == was[0] && r.track(2).colour == was[2]);

    // Copies after the last selected track, in order, one undo step.
    r.select({0, 2});
    const std::string n0 = r.track(0).name, n2 = r.track(2).name, n1 = r.track(1).name,
                      n3 = r.track(3).name;
    r.shell.invoke(QStringLiteral("track.duplicate"), -1);
    CHECK(r.track_count() == 6);
    CHECK(r.track(1).name == n1 && r.track(2).name == n2);
    CHECK(r.track(3).name.rfind(n0, 0) == 0 && r.track(3).name.find(".dup") != std::string::npos);
    CHECK(r.track(4).name.rfind(n2, 0) == 0 && r.track(4).name.find(".dup") != std::string::npos);
    CHECK(r.track(5).name == n3);
    CHECK(r.session.selectedTracks() == QList<int>({3, 4}));
    CHECK(r.session.controller().undo(why));
    CHECK(r.track_count() == 4);
    return 0;
}

int delete_non_contiguous() {
    TrackMenuRig r(4, true);
    const std::uint64_t keep1 = r.track_id(1), keep3 = r.track_id(3);
    r.select({0, 2});
    r.shell.invoke(QStringLiteral("track.delete"), -1);
    CHECK(r.track_count() == 2);
    CHECK(r.track_id(0) == keep1 && r.track_id(1) == keep3);
    return 0;
}

// An Edit group links edits on the timeline, never a track command: a range on
// one member covers both, and Delete takes the member it was made on.
int commands_stay_off_linked_tracks() {
    TrackMenuRig r(4, true);
    EditController& c = r.session.controller();
    std::string why;
    CHECK(c.group_track_list({0, 1}, "Kit", model::kGroupEdit, -1, why));
    c.select_range(1, 0, 48000);
    CHECK((c.selected_tracks() == std::vector<int>{0, 1}));
    CHECK(r.session.selectedTracks() == QList<int>({1}));
    r.shell.invoke(QStringLiteral("track.toggle_mute"), -1);
    CHECK(r.mix(1).mute && !r.mix(0).mute);
    r.shell.invoke(QStringLiteral("track.hide"), -1);
    CHECK(r.views.hiddenCount() == 1);
    CHECK(r.views.showAllHeld());

    const std::uint64_t keep = r.track_id(0), gone = r.track_id(1);
    c.select_range(1, 0, 48000);
    r.shell.invoke(QStringLiteral("track.delete"), -1);
    CHECK(r.track_count() == 3 && r.track_id(0) == keep && r.track_id(1) != gone);
    CHECK(c.undo(why) && r.track_count() == 4);
    // Both picked by hand: both go.
    r.select({0, 1});
    r.shell.invoke(QStringLiteral("track.delete"), -1);
    CHECK(r.track_count() == 2 && r.track_id(0) != keep);
    return 0;
}

int mute_and_solo() {
    TrackMenuRig r(4, true);
    // Track 2 is muted, track 0 is not: mixed states.
    r.select({2});
    r.shell.invoke(QStringLiteral("track.toggle_mute"), -1);
    CHECK(r.mix(2).mute && !r.mix(0).mute);
    r.select({0, 2});
    r.shell.invoke(QStringLiteral("track.toggle_mute"), -1);
    CHECK(r.mix(0).mute && r.mix(2).mute && !r.mix(1).mute && !r.mix(3).mute);
    r.shell.invoke(QStringLiteral("track.toggle_mute"), -1);
    CHECK(!r.mix(0).mute && !r.mix(2).mute);

    r.shell.invoke(QStringLiteral("track.toggle_solo"), -1);
    CHECK(r.mix(0).solo && r.mix(2).solo && !r.mix(1).solo);

    // An explicit target outside the selection acts alone.
    r.shell.invoke(QStringLiteral("track.toggle_mute"), 3);
    CHECK(r.mix(3).mute && !r.mix(0).mute && !r.mix(2).mute);
    CHECK(r.session.selectedTracks() == QList<int>({0, 2}));
    return 0;
}

int hide_with_armed_track() {
    TrackMenuRig r(4, true);
    r.select({0, 2});
    r.shell.invoke(QStringLiteral("track.hide"), -1);
    CHECK(r.views.rows().at(0).toMap().value(QStringLiteral("hidden")).toBool());
    CHECK(r.views.rows().at(2).toMap().value(QStringLiteral("hidden")).toBool());
    CHECK(!r.views.rows().at(1).toMap().value(QStringLiteral("hidden")).toBool());
    CHECK(r.views.notice().isEmpty());
    CHECK(r.views.hiddenCount() == 2);

    // One of the two is armed: the other hides, the armed one stays, and one
    // held message names it.
    std::string why;
    CHECK(r.views.showAllHeld());
    r.engine.armed[2] = true;
    r.shell.invoke(QStringLiteral("track.hide"), -1);
    CHECK(r.views.rows().at(0).toMap().value(QStringLiteral("hidden")).toBool());
    CHECK(!r.views.rows().at(2).toMap().value(QStringLiteral("hidden")).toBool());
    CHECK(r.views.notice().contains(QString::fromStdString(r.track(2).name)));
    CHECK(r.views.notice().contains(QStringLiteral("record-armed")));
    return 0;
}

int arm_and_bounce_from_the_menu() {
    TrackMenuRig r(4, true);
    CHECK(r.show_window());
    r.select({0, 2});
    QQuickItem* name2 = nullptr;
    CHECK(QTest::qWaitFor([&]() {
        name2 = r.item("trackNameArea2");
        return name2 != nullptr && name2->isVisible();
    }));
    r.click(name2, Qt::RightButton);
    CHECK(r.item("trackMenu")->isVisible());

    // Both arm: the engine is asked once per track.
    r.press("trackArm");
    int armed_sent = 0;
    bool t0 = false, t2 = false;
    for (const auto& s : r.engine.sent) {
        if (s.command != "track.toggle_arm") continue;
        ++armed_sent;
        t0 = t0 || s.target == 0;
        t2 = t2 || s.target == 2;
    }
    CHECK(armed_sent == 2 && t0 && t2);

    // Bounce Tracks opens the window on the Tracks source, both ticked.
    r.click(name2, Qt::RightButton);
    r.press("trackBounceTracks");
    QQuickItem* win = r.item("bounceWindow");
    CHECK(win != nullptr && QTest::qWaitFor([&]() { return win->isVisible(); }));
    CHECK(win->property("sourceKind").toString() == QStringLiteral("tracks"));
    CHECK(win->property("tracksOn").toList() == QVariantList({0, 2}));

    // Asked again while open, with another selection: the window stays and follows.
    r.select({1, 3});
    r.shell.invokeWith(QStringLiteral("window.bounce"), -1, QStringLiteral("tracks"));
    CHECK(win->isVisible());
    CHECK(win->property("tracksOn").toList() == QVariantList({1, 3}));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (colour_and_duplicate() || delete_non_contiguous() || commands_stay_off_linked_tracks() ||
        mute_and_solo() ||
        hide_with_armed_track() || arm_and_bounce_from_the_menu()) {
        return 1;
    }
    std::printf("ui track selection commands: ok\n");
    return 0;
}
