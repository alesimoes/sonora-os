// SPDX-License-Identifier: GPL-3.0-or-later
//
// A section's caption on a channel strip (INSERTS, SENDS, OUTPUT): nine
// pixel capitals over a one pixel divider, so the strip reads as groups and
// not as one column of rows that all look alike (usability review,
// finding 6). Zero high while `shown` is false, so a hidden section leaves
// no gap.
import QtQuick
import Sonora

Item {
    id: h
    property string label
    property bool shown: true
    property string note: ""

    visible: shown
    // A pixel more than the capitals and the words a pixel up, or their feet sit on the rule and
    // the caption runs into the first row under it.
    height: shown ? 10 : 0

    Text {
        anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter
                  verticalCenterOffset: -1 }
        text: h.label.toUpperCase()
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }
    Text {
        anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter
                  verticalCenterOffset: -1 }
        visible: h.note.length > 0
        text: h.note
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 1
        color: Theme.borderSubtle
    }
}
