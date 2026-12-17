// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono's curve window on its faceplate: the side width against
// frequency, drawn from the four controls' positions and the unit's bypass.
// It shows what the parameters say, never a measurement; the drawing itself
// is BassMonoCurveItem (bass_mono_curve.h holds the formulas).
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    property bool bypassed: false
    property color ink: "#efe4c2"
    implicitWidth: 260
    implicitHeight: 110

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: "#12161a"; border.color: "#050507"
    }
    BassMonoCurve {
        id: curve
        objectName: "faceBassMonoCurve"
        anchors.fill: parent
        freqPosition: win.face.now("mono_below").position
        slopeStep: Math.max(0, win.face.now("slope").step)
        lowPosition: win.face.now("width_low").position
        highPosition: win.face.now("width_high").position
        bypassed: win.bypassed
        ink: win.ink
    }
    // The pointer's reading on the plot, in the corner so it never covers the curve's name.
    Text {
        objectName: "faceBassMonoHover"
        visible: text !== ""
        text: curve.hoverText
        anchors { right: parent.right; rightMargin: 10; bottom: parent.bottom; bottomMargin: 2 }
        color: "#ffb02e"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }
}
