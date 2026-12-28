// SPDX-License-Identifier: GPL-3.0-or-later
//
// A knob of AS Stereo Lock with its name and its value, unit included,
// printed under it. `cx` is where its hub sits across the row.
import QtQuick
import Sonora

Item {
    id: dial
    required property FaceBridge face
    required property string param
    property string label: ""
    property var marks: []
    property real cx: 0
    property color ink: "#efe6c8"
    visible: face.has(param)

    FaceKnob {
        face: dial.face; param: dial.param
        size: 36; look: "pointer"; pointerColour: "#3fd0c4"
        x: dial.cx - size / 2; y: 0
        marks: dial.marks; markPx: 11; markRadius: size / 2 + 6; anchored: true; ink: "#b3ab92"
    }
    Text {
        x: dial.cx - width / 2; y: 50
        text: dial.label; color: dial.ink
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
    }
    Text {
        objectName: "stereoLockReadout_" + dial.param
        x: dial.cx - width / 2; y: 65
        text: dial.face.now(dial.param).text; color: "#b3ab92"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
}
