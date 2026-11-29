// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pan of a track in its Edit header, where the row is tall enough for it
// (jumbo and taller): the Mix strip's own pan control (StripPan.qml), given
// what it reads of a strip. The value under the hand comes from the mixer's
// signal while it is held, as on the strip: the document is not edited until
// the hand lets go. `owner` is the EditWindow that owns the models.
import QtQuick
import Sonora

Item {
    id: host
    required property var owner
    required property int track
    // What StripPan reads of its strip.
    readonly property bool isBus: false
    readonly property bool hasPan: true
    property bool stereo: false
    property bool selected: false
    readonly property var shell: owner.shell
    readonly property var session: owner.session
    readonly property var mixer: owner.mixer
    property bool panHeld: false
    property real heldPan: 0
    readonly property real shownPan: panHeld ? heldPan : (owner.session.pans[track] || 0)

    objectName: "headerPan" + track
    height: 30

    Connections {
        target: host.owner.mixer
        function onPanHeld(track, held, value) {
            if (track !== host.track) return
            host.panHeld = held
            host.heldPan = value
        }
    }
    StripPan {
        anchors.fill: parent
        strip: host
        tag: "header"
    }
}
