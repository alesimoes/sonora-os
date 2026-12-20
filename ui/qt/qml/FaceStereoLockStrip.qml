// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band of AS Stereo Lock: its name and live range, the BAL switch and the
// MAX, TARGET and AMOUNT knobs, and the balance and correlation meters under
// them (docs/plugins/as-stereo-lock.md). A band the processor skips (BAL off
// and AMOUNT 0) is drawn at 55 % but stays live: touching a control brings it back.
import QtQuick
import Sonora

Item {
    id: strip
    required property FaceBridge face
    required property StereoLockMath math
    required property int band
    property bool bypassed: false
    property color ink: "#efe6c8"
    readonly property var names: ["LOW", "LOW MID", "MID", "UPPER MID", "PRESENCE", "AIR"]
    function hzAt(marker) { return math.hzOfPosition(face.now(math.xoverKey(marker)).position) }
    readonly property real lowHz: band === 0 ? 20 : hzAt(band - 1)
    readonly property real highHz: band === 5 ? 20000 : hzAt(band)
    readonly property bool balanceOn: face.now(math.bandKey(band, "balance")).step === 1
    readonly property bool amountZero: face.now(math.bandKey(band, "amount")).position < 0.0005
    readonly property bool skipped: !balanceOn && amountZero
    function reading(which) {
        const v = face.curveValue(math.curveId(which), band)
        // NaN, or the processor's no-reading sentinel (stereo_lock_layout.h)
        return isFinite(v) && v > -500 ? v : NaN
    }

    objectName: "stereoLockStrip_" + band
    width: 176; height: 280
    opacity: skipped ? 0.55 : 1

    Rectangle { anchors.fill: parent; radius: 3; color: "#1b2328"; border.color: "#171d21" }
    Text {
        x: 8; y: 3; text: strip.names[strip.band]; color: strip.ink
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; letterSpacing: 1 }
    }
    Text {
        objectName: "stereoLockRange_" + strip.band
        anchors { right: parent.right; rightMargin: 8 }
        y: 3; text: strip.math.rangeText(strip.lowHz, strip.highHz); color: "#b3ab92"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }

    FaceStereoLockSwitch {
        face: strip.face; param: strip.math.bandKey(strip.band, "balance")
        x: 52 - width / 2; y: 56 - height / 2
        textOn: "BAL ON"; textOff: "BAL OFF"; ink: strip.ink
    }
    Repeater {
        model: [
            { what: "max", label: "MAX", cx: 132, cy: 52, marks: ["0", "3", "6"] },
            { what: "target", label: "TARGET", cx: 44, cy: 133, marks: ["0", "0.5", "0.95"] },
            { what: "amount", label: "AMOUNT", cx: 132, cy: 133, marks: ["0", "50", "100"] }
        ]
        Item {
            required property var modelData
            FaceKnob {
                face: strip.face; param: strip.math.bandKey(strip.band, parent.modelData.what)
                size: 36; look: "pointer"; pointerColour: "#3fd0c4"
                x: parent.modelData.cx - size / 2; y: parent.modelData.cy - size / 2
                marks: parent.modelData.marks; markPx: 11; markRadius: size / 2 + 8; ink: "#b3ab92"
            }
            Text {
                x: parent.modelData.cx - width / 2; y: parent.modelData.cy + 31
                text: parent.modelData.label; color: strip.ink
                font { family: Theme.fontFamily; pixelSize: 12; weight: Font.Bold; letterSpacing: 0.6 }
            }
        }
    }

    StereoLockMeter {
        id: meter
        objectName: "stereoLockMeter_" + strip.band
        y: 180
        width: 176; height: 100
        balanceIn: strip.reading(strip.math.balanceIn)
        balanceOut: strip.reading(strip.math.balanceOut)
        corrIn: strip.reading(strip.math.corrIn)
        corrOut: strip.reading(strip.math.corrOut)
        target: strip.face.now(strip.math.bandKey(strip.band, "target")).position * 0.95
        bypassed: strip.bypassed
        balanceActive: strip.balanceOn
        // The correlation stage works when AMOUNT is above zero.
        corrActive: !strip.amountZero
        ink: strip.ink
        Accessible.role: Accessible.Indicator
        Accessible.name: "Band " + (strip.band + 1) + " balance and correlation"
        Accessible.description: balanceText + "; " + corrText
    }
    // At most 30 repaints a second, and none while the panel is hidden.
    Timer {
        interval: 33; repeat: true; running: strip.visible
        onTriggered: meter.advance(interval)
    }
}
