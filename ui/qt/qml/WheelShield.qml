// SPDX-License-Identifier: GPL-3.0-or-later
//
// Takes the wheel over its whole area while `active`, so that a window open
// above a fader, a pan or the timeline never lets the wheel through to them.
// It sits above the window's content and below its overlays, which keep the
// wheel for their own lists and knobs. Buttons pass through it untouched.
import QtQuick

MouseArea {
    acceptedButtons: Qt.NoButton
    property bool active: false
    visible: active
    onWheel: (w) => w.accepted = true
}
