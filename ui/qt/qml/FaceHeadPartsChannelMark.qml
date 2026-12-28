// SPDX-License-Identifier: GPL-3.0-or-later
//
// "CH n" beside a head's group of controls: lit while that channel plays, an
// empty outline otherwise. A click selects it. Centred on (cx, cy).
import QtQuick
import Sonora

Rectangle {
    id: mark
    required property FaceBridge face
    // The steps of "channel" that are this group; the first is the one a click picks.
    property var channels: []
    property string text
    property real cx: 0
    property real cy: 0
    property color ink: "#e4e4e0"
    readonly property bool live: !face.channelIdle(channels)

    objectName: "faceChannelMark_" + channels[0]
    x: cx - width / 2
    y: cy - height / 2
    width: words.implicitWidth + 10
    height: 13
    radius: 3
    visible: face.has("channel")
    color: live ? "#ffb02e" : "transparent"
    border.color: live ? "#000000" : mark.ink
    border.width: 1
    opacity: live ? 1 : 0.55
    Accessible.role: Accessible.RadioButton
    Accessible.name: "Channel " + (channels[0] + 1)
    Accessible.checked: live
    Accessible.onPressAction: face.pick("channel", channels[0])

    Text {
        id: words
        anchors.centerIn: parent
        text: mark.text
        color: mark.live ? "#111111" : mark.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
    }
    MouseArea {
        anchors.fill: parent
        anchors.margins: -2
        cursorShape: Qt.PointingHandCursor
        onClicked: mark.face.wakeChannel(mark.channels)
    }
}
