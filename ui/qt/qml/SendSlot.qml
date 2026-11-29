// SPDX-License-Identifier: GPL-3.0-or-later
//
// One send slot, A to J, on a channel strip (ADR-0022). Empty: a sunken
// well with the slot's letter; click it to choose a bus. In use: the bus's
// name and the send's level, raised; "P" marks a pre-fader send, and a
// muted send is drawn in the mute colour, as Pro Tools greys it. Click a
// used slot for its send window (SendModel, send_controller.h).
import QtQuick
import Sonora

Rectangle {
    id: s
    property SendModel sends: null
    property int stripIndex: 0
    property int slot: 0
    property var info: ({ present: false, letter: "?" })
    readonly property bool present: info.present === true

    objectName: "send_" + stripIndex + "_" + slot
    height: Theme.insertSlotHeight
    radius: Theme.radiusSmall
    color: !present ? (area.containsMouse ? Theme.panel : Theme.sunken)
           : info.mute ? Theme.panel
           : (area.containsMouse ? Theme.hover : Theme.raised)
    border.width: 1
    border.color: present && info.mute ? Theme.mute
                  : !present && area.containsMouse ? Theme.accent : Theme.borderSubtle
    // What an empty slot shows under the pointer: what a click does.
    readonly property string emptyHint: width >= 76 ? "+ Send " + info.letter : "+ " + info.letter

    Text {
        id: busName
        // Not anchored to `level`: its width would be bound to its own
        // visibility (a binding loop); the margin is the level's room.
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom
                  leftMargin: Theme.space1
                  topMargin: 0; bottomMargin: s.present ? 3 : 0
                  rightMargin: level.visible ? level.implicitWidth + 2 * Theme.space1 : 0 }
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: s.present ? Text.AlignLeft : Text.AlignHCenter
        elide: Text.ElideRight
        text: !s.present ? (area.containsMouse ? s.emptyHint : "") : (s.info.pre ? "P " : "") + s.info.bus
        color: !s.present ? Theme.accent : s.info.mute ? Theme.textSecondary : Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption
               weight: s.present ? Font.DemiBold : Font.Normal }
    }
    // The send's level as a thin bar along the slot's foot: -60 dB to +12 dB.
    Rectangle {
        id: bar
        objectName: "sendBar_" + s.stripIndex + "_" + s.slot
        visible: s.present
        anchors { left: parent.left; bottom: parent.bottom; leftMargin: 2; bottomMargin: 2 }
        height: 2
        radius: 1
        readonly property real db: s.present && s.info.levelDb !== undefined ? s.info.levelDb : -120
        readonly property real fraction: Math.max(0, Math.min(1, (db + 60) / 72))
        width: (s.width - 4) * fraction
        color: s.info.mute ? Theme.textTertiary : db > 0.05 ? Theme.caution : Theme.accent
    }
    Text {
        id: level
        anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
        visible: s.present && s.width >= 56
        text: s.present ? s.info.levelText : ""
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 } }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: s.present ? Qt.ArrowCursor : Qt.PointingHandCursor
        onClicked: if (s.sends !== null) s.sends.slotClicked(s.stripIndex, s.slot)
    }
}
