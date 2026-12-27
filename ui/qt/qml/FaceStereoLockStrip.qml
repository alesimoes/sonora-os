// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band of AS Stereo Lock: its name and live range, SOLO, and its meters
// (balance, correlation, width, compression), before and after
// (docs/plugins/as-stereo-lock.md). A click on it brings its controls up in
// the row below. A band nothing works on is drawn at 55 %.
import QtQuick
import Sonora

Item {
    id: strip
    required property FaceBridge face
    required property StereoLockMath math
    required property int band
    required property bool oldLaw
    property bool bypassed: false
    property bool selected: false
    property color ink: "#efe6c8"
    signal picked()
    required property string name
    required property string range
    function above0(what) { return face.now(math.bandKey(band, what)).position >= 0.0005 }
    // STRENGTH is the new law's only.
    readonly property bool strong: oldLaw || face.now("strength").position >= 0.0005
    readonly property bool balanceOn: face.now(math.bandKey(band, "balance")).step === 1 && strong && (oldLaw || above0("bal_depth"))
    readonly property bool narrowOn: strong && above0(oldLaw ? "amount" : "depth")
    readonly property bool compOn: face.now(math.bandKey(band, "comp")).step > 0
    readonly property bool skipped: !balanceOn && !narrowOn && !compOn
    function reading(which, series) {
        const v = face.curveValue(math.curveId(which), math.point(series, band))
        // NaN, or the processor's no-reading sentinel (stereo_lock_layout.h)
        return isFinite(v) && v > -500 ? v : NaN
    }

    objectName: "stereoLockStrip_" + band
    width: 176; height: 236
    opacity: skipped ? 0.55 : 1
    activeFocusOnTab: true
    Keys.onSpacePressed: picked()
    Keys.onReturnPressed: picked()
    Accessible.role: Accessible.RadioButton
    Accessible.name: "Band " + (band + 1) + ", " + name + ", " + range
    Accessible.checked: selected

    Rectangle {
        anchors.fill: parent; radius: 3; color: "#1b2328"
        border.color: strip.selected || strip.activeFocus ? "#3fd0c4" : "#171d21"
        border.width: strip.selected ? 2 : 1
    }
    MouseArea {
        objectName: "stereoLockPick_" + strip.band
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: { strip.forceActiveFocus(); strip.picked() }
    }
    Text {
        x: 8; y: 5; text: strip.name; color: strip.ink
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; letterSpacing: 1 }
    }
    Text {
        objectName: "stereoLockRange_" + strip.band
        anchors { right: parent.right; rightMargin: 8 }
        y: 5; text: strip.range; color: "#b3ab92"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    Text {
        x: 8; y: 30; text: strip.selected ? "SELECTED" : "CLICK TO EDIT"
        color: strip.selected ? "#3fd0c4" : "#b3ab92"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    FaceStereoLockSwitch {
        face: strip.face; param: strip.math.bandKey(strip.band, "solo")
        x: 106; y: 26; width: 62; height: 22
        textOn: "SOLO"; textOff: "SOLO"; ink: strip.ink
    }

    StereoLockMeter {
        id: meter
        objectName: "stereoLockMeter_" + strip.band
        y: 56
        width: 176; height: 178
        balanceIn: strip.reading(strip.math.balance, 0)
        balanceOut: strip.reading(strip.math.balance, 1)
        corrIn: strip.reading(strip.math.correlation, 0)
        corrOut: strip.reading(strip.math.correlation, 1)
        widthIn: strip.reading(strip.math.width, 0)
        widthOut: strip.reading(strip.math.width, 1)
        reductionMid: strip.reading(strip.math.reduction, 0)
        reductionSide: strip.reading(strip.math.reduction, 1)
        target: strip.face.now(strip.math.bandKey(strip.band, "target")).position * 0.95
        bypassed: strip.bypassed
        balanceActive: strip.balanceOn
        corrActive: strip.narrowOn
        compActive: strip.compOn
        ink: strip.ink
        Accessible.role: Accessible.Indicator
        Accessible.name: "Band " + (strip.band + 1) + " balance, correlation, width and compression"
        Accessible.description: balanceText + "; " + corrText + "; " + widthText + "; " + reductionText
    }
    // At most 30 repaints a second, and none while the panel is hidden.
    Timer {
        interval: 33; repeat: true; running: strip.visible
        onTriggered: meter.advance(interval)
    }
}
