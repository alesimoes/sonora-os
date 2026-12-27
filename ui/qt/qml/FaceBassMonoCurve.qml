// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono's curve window on its faceplate: the level of the sides
// against frequency, drawn from the controls' positions and the unit's bypass
// (BassMonoCurveItem; bass_mono_curve.h holds the formulas), and under it what
// the unit measures in the low end, before and after: the correlation and the
// level of the sides.
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    property bool bypassed: false
    property color ink: "#efe4c2"
    implicitWidth: 260
    implicitHeight: 204

    // A meter's value, or "--": none yet, or the processor's no-reading
    // sentinel (bass_mono.h kNoReading).
    function reading(id, decimals) {
        const m = face.meterValues[id]
        return m !== undefined && m.valid === true && m.value > -500 ? m.value.toFixed(decimals) : "--"
    }

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: "#12161a"; border.color: "#050507"
    }
    BassMonoCurve {
        id: curve
        objectName: "faceBassMonoCurve"
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 146
        freqPosition: win.face.now("freq").position
        slopeStep: Math.max(0, win.face.now("slope").step)
        lowPosition: win.face.now("width_low").position
        highPosition: win.face.now("width_high").position
        cleanOnDial: win.face.now("clean_law").step === 1
        bypassed: win.bypassed
        ink: win.ink
    }
    Text {
        objectName: "faceBassMonoFold"
        x: 10; y: 148
        text: curve.foldText
        color: win.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }
    Text {
        objectName: "faceBassMonoCorr"
        x: 10; y: 163
        text: "low-end correlation  " + win.reading("low_corr_in", 2) + " in, " + win.reading("low_corr_out", 2) + " out"
        color: win.ink
        font { family: Theme.fontFamily; pixelSize: 10 }
    }
    Text {
        objectName: "faceBassMonoSide"
        x: 10; y: 176
        text: "low-end sides  " + win.reading("low_side_in", 1) + " in, " + win.reading("low_side_out", 1) + " out dBFS"
        color: win.ink
        font { family: Theme.fontFamily; pixelSize: 10 }
    }
    // The pointer's reading on the plot, on a line of its own.
    Text {
        objectName: "faceBassMonoHover"
        visible: text !== ""
        text: curve.hoverText
        x: 10; y: 189
        color: "#ffb02e"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }
}
