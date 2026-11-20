// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which track's state the Track menu spreads, and what the header buttons and
// keys do on a selection (ui.track_menu_followups, after ui.track_context_menu):
//
//   - Mute, Solo and Record Arm from the menu set every selected track to the
//     opposite of the RIGHT-CLICKED track's state;
//   - the header M and S buttons and the M/S keys act on the whole selection when
//     their track is in it, and on that track alone when it is not;
//   - the header arm button, plain click, arms its own track only (a plain
//     click is one engine command; Shift-click spreads).
#include <QGuiApplication>
#include <cstdio>

#include "track_menu_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

namespace {

bool open_menu_on(TrackMenuRig& r, int track) {
    const QByteArray name = "trackNameArea" + QByteArray::number(track);
    QQuickItem* area = nullptr;
    if (!QTest::qWaitFor([&]() {
            area = r.item(name.constData());
            return area != nullptr && area->isVisible();
        })) {
        return false;
    }
    r.click(area, Qt::RightButton);
    return r.item("trackMenu")->isVisible();
}

bool header_ready(TrackMenuRig& r, const char* name) {
    return QTest::qWaitFor([&]() {
        QQuickItem* it = r.item(name);
        return it != nullptr && it->isVisible();
    });
}

int sent_arms(TrackMenuRig& r, int track) {
    int n = 0;
    for (const auto& s : r.engine.sent) n += (s.command == "track.toggle_arm" && s.target == track) ? 1 : 0;
    return n;
}

// Tracks 0 and 2 selected. Scenario A: 2 is muted and clicked, so both unmute
// (the first selected, 0, is not muted: the old rule would mute both).
// Scenario B: 0 is muted and 2 is not, 2 is clicked: both mute (the old rule,
// reading 0, would unmute both). Either way one of them tells the rules apart.
int menu_reference_is_the_clicked_track() {
    for (const int clicked : {2, 0}) {
        const int other = clicked == 2 ? 0 : 2;
        for (const bool solo : {false, true}) {
            TrackMenuRig r(4, true);
            CHECK(r.show_window());
            r.select({clicked});
            r.shell.invoke(QString::fromLatin1(solo ? "track.toggle_solo" : "track.toggle_mute"), -1);
            r.select({0, 2});
            const auto on = [&](int t) { return solo ? r.mix(t).solo : r.mix(t).mute; };
            CHECK(on(clicked) && !on(other));
            CHECK(open_menu_on(r, clicked));
            r.press(solo ? "trackSolo" : "trackMute");
            // Clicked track was on: both go off.
            CHECK(!on(0) && !on(2));
        }
    }
    return 0;
}

int menu_arm_reference_is_the_clicked_track() {
    for (const int clicked : {2, 0}) {
        TrackMenuRig r(4, true);
        CHECK(r.show_window());
        r.select({0, 2});
        r.engine.armed[static_cast<std::size_t>(clicked)] = true;
        CHECK(open_menu_on(r, clicked));
        r.press("trackArm");
        // The clicked one is armed, so the opposite is "disarmed": only it toggles.
        CHECK(sent_arms(r, clicked) == 1 && sent_arms(r, clicked == 2 ? 0 : 2) == 0);
    }
    return 0;
}

int header_mute_and_solo_follow_the_selection() {
    TrackMenuRig r(4, true);
    CHECK(r.show_window());
    r.select({0, 2});
    CHECK(header_ready(r, "editMute0") && header_ready(r, "editMute1") && header_ready(r, "editSolo2"));
    r.click(r.item("editMute0"));
    CHECK(r.mix(0).mute && r.mix(2).mute && !r.mix(1).mute && !r.mix(3).mute);
    r.click(r.item("editSolo2"));
    CHECK(r.mix(0).solo && r.mix(2).solo && !r.mix(1).solo);
    // A track outside the selection acts alone and the selection stays.
    r.click(r.item("editMute1"));
    CHECK(r.mix(1).mute && r.mix(0).mute && r.mix(2).mute);
    return 0;
}

int header_arm_plain_click_is_one_track() {
    TrackMenuRig r(4, true);
    CHECK(r.show_window());
    r.select({0, 2});
    CHECK(header_ready(r, "arm0"));
    r.click(r.item("arm0"));
    CHECK(sent_arms(r, 0) == 1 && sent_arms(r, 2) == 0);
    return 0;
}

int key_acts_on_the_selection() {
    TrackMenuRig r(4, true);
    CHECK(r.show_window());
    r.select({0, 2});
    // A key (Shift+M, Shift+S in the Pro Tools map) reaches the command with the
    // selected track as its target: the rig's map has no such key, so send it so.
    const int target = r.session.selectedTrackForCommands();
    CHECK(target == 0 || target == 2);
    r.shell.invoke(QStringLiteral("track.toggle_mute"), target);
    CHECK(r.mix(0).mute && r.mix(2).mute && !r.mix(1).mute);
    r.shell.invoke(QStringLiteral("track.toggle_solo"), target);
    CHECK(r.mix(0).solo && r.mix(2).solo && !r.mix(1).solo);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (menu_reference_is_the_clicked_track() || menu_arm_reference_is_the_clicked_track() ||
        header_mute_and_solo_follow_the_selection() || header_arm_plain_click_is_one_track() ||
        key_acts_on_the_selection()) {
        return 1;
    }
    std::printf("ui track selection controls: ok\n");
    return 0;
}
