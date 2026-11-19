// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track menu on a selection of tracks: a right-click on one of the
// selected names keeps the selection, the first line says how many tracks
// the menu acts on, and the items that act on one track at a time are dimmed
// for two (the plan ui.track_context_menu).
#include <QGuiApplication>
#include <cstdio>

#include "track_menu_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

namespace {

QString text_of(TrackMenuRig& r, const char* name) {
    QQuickItem* it = r.item(name);
    return it != nullptr ? it->property("text").toString() : QStringLiteral("<none>");
}

int test_two_tracks_and_one(bool sources) {
    TrackMenuRig r(3, sources);
    CHECK(r.show_window());
    r.select({0, 2});
    QQuickItem* name2 = nullptr;
    CHECK(QTest::qWaitFor([&]() {
        name2 = r.item("trackNameArea2");
        return name2 != nullptr && name2->isVisible();
    }));

    // Right-click on a selected name: the selection stays, the menu opens.
    r.click(name2, Qt::RightButton);
    CHECK(r.session.selectedTracks() == QList<int>({0, 2}));
    QQuickItem* menu = r.item("trackMenu");
    CHECK(menu != nullptr && menu->isVisible());
    CHECK(text_of(r, "trackMenuHeader") == QStringLiteral("2 tracks selected"));
    for (const char* on : {"trackNew", "trackDuplicate", "trackDelete", "trackColourItem",
                           "trackGroup", "trackHide", "trackMute", "trackSolo", "trackArm"}) {
        CHECK(r.available(on));
    }
    for (const char* off : {"trackRename", "trackMoveUp", "trackMoveDown", "trackFreeze",
                            "trackCommit", "trackUnfreeze", "trackProcess", "trackProcessWith"}) {
        CHECK(!r.available(off));
    }
    CHECK(r.item("trackMultiNote") != nullptr);
    CHECK(text_of(r, "trackMultiNote").contains(QStringLiteral("one track at a time")));
    // Nothing is hidden: nothing to show.
    CHECK(!r.available("trackShowAll"));
    // An engine with sources bounces the tracks; one without says so.
    CHECK(r.available("trackBounceTracks") == sources);
    CHECK((r.item("trackBounceNote") != nullptr) == !sources);

    // Right-click on a name outside the selection: that track alone.
    r.press("trackNew");  // closes the menu (its dialog is not under test)
    QQuickItem* name1 = r.item("trackNameArea1");
    CHECK(name1 != nullptr);
    r.click(name1, Qt::RightButton);
    CHECK(r.session.selectedTracks() == QList<int>({1}));
    CHECK(text_of(r, "trackMenuHeader") == r.session.trackNames().at(1));
    CHECK(r.available("trackRename") && r.available("trackMoveUp") && r.available("trackMoveDown"));
    CHECK(!r.available("trackGroup"));
    CHECK(r.item("trackMultiNote") == nullptr);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (test_two_tracks_and_one(true)) return 1;
    if (test_two_tracks_and_one(false)) return 1;
    std::printf("ui track menu multi: ok\n");
    return 0;
}
