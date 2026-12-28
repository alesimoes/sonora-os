// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "bulwark" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "channel", "gain", "bass", "middle", "treble", "master", "gain_2", "bass_2", "middle_2", "treble_2",
        "master_2", "gain_3", "master_3", "presence", "depth", "boost", "power"
    ]

    objectName: "faceHeadBulwark"
    width: 900
    height: 314
    // Its slice draws it.
}
