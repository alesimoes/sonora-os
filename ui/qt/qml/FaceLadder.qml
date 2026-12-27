// SPDX-License-Identifier: GPL-3.0-or-later
//
// An LED ladder: a column (or row) of 7 px segments, 2 px apart, showing a
// meter in dB from `floorDb` to `ceilDb`. A level ladder fills from the
// bottom (or the left); a gain-reduction ladder (`falling`) fills from the
// top, its value being the reduction, 0 dB or more. With no frame it stays
// dark and says so: it never shows a zero reading it was not given.
import QtQuick
import Sonora

Item {
    id: ladder
    property real value: 0
    property bool valid: false
    property real floorDb: -60
    property real ceilDb: 0
    property int segments: 24
    property bool vertical: true
    property bool falling: false
    // Above this level a segment is amber, above `redDb` red (level ladders).
    property real amberDb: -12
    property real redDb: -3
    property color green: "#3dd68c"
    property color amber: "#f2b33d"
    property color red: "#f0524f"
    property color off: "#23262a"
    property color ink: "#f1efe6"

    readonly property real span: ceilDb - floorDb
    readonly property int pitch: 9
    function levelOf(i) { return floorDb + span * (i + 1) / segments }
    function litAt(i) {
        if (!valid) return false
        if (falling) return value >= (ceilDb - floorDb) * (i + 0.5) / segments
        return value >= levelOf(i) - span / segments / 2
    }
    function colourOf(i) {
        if (falling) return amber
        return levelOf(i) > redDb ? red : levelOf(i) > amberDb ? amber : green
    }

    width: vertical ? 10 : segments * pitch - 2
    height: vertical ? segments * pitch - 2 : 10

    Repeater {
        model: ladder.segments
        Rectangle {
            required property int index
            objectName: "faceLadderSegment_" + index
            readonly property int at: ladder.falling || !ladder.vertical ? index : ladder.segments - 1 - index
            x: ladder.vertical ? 0 : at * ladder.pitch
            y: ladder.vertical ? at * ladder.pitch : 0
            width: ladder.vertical ? 10 : 7
            height: ladder.vertical ? 7 : 10
            radius: 1
            color: ladder.litAt(index) ? ladder.colourOf(index) : ladder.off
        }
    }
    Text {
        objectName: "faceLadderNoData"
        visible: !ladder.valid
        anchors.centerIn: parent
        rotation: ladder.vertical ? -90 : 0
        text: "no data"
        color: ladder.ink
        font { family: Theme.fontFamily; pixelSize: 8 }
    }
}
