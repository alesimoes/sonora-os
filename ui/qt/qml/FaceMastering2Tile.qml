// SPDX-License-Identifier: GPL-3.0-or-later
//
// One of the fourteen tiles of AS Mastering: the stage's number and name, what
// it is doing to the level now (its gain reduction where it has one, else its
// change), its own bypass, and whether Master may set it (A) or not (M). A
// click opens the stage's panel; a hover says why it is on or off.
import QtQuick
import Sonora
import "FaceMastering2.js" as M

Rectangle {
    id: tile
    required property FaceBridge face
    required property int stage
    property bool chosen: false
    property string reason: ""
    property color ink: "#efe6c8"
    signal picked()
    readonly property bool lit: face.now(M.onKey(stage)).step === 1
    readonly property bool manual: face.now(M.manualKey(stage)).step === 1
    readonly property real reduction: face.curveValue("stage_gr", stage)
    readonly property real change: face.curveValue("stage_change", stage)
    readonly property bool reduces: isFinite(reduction) && reduction >= 0.05
    readonly property real shown: reduces ? -reduction : change
    readonly property string levelText: !lit ? "off" : !isFinite(shown) ? "--"
        : (shown >= 0 ? "+" : "") + shown.toFixed(1)

    objectName: "m2Tile_" + stage
    width: 58; height: 88; radius: 3
    color: chosen ? "#3a434d" : "#20262c"
    border.color: chosen || activeFocus ? "#d9a441" : "#0d1013"
    border.width: chosen || activeFocus ? 2 : 1
    activeFocusOnTab: true
    Keys.onSpacePressed: picked()
    Keys.onReturnPressed: picked()
    Accessible.role: Accessible.PageTab
    Accessible.name: (stage + 1) + " " + M.stages[stage].name
    Accessible.description: reason

    MouseArea {
        id: area
        objectName: "m2TileArea_" + tile.stage
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: tile.picked()
    }
    Text {
        x: 5; y: 4; height: 13
        text: tile.stage + 1
        color: tile.ink; opacity: 0.7
        font { family: Theme.fontFamily; pixelSize: 10 }
    }
    Text {
        x: 2; y: 18; width: parent.width - 4; height: 14
        horizontalAlignment: Text.AlignHCenter
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
        text: M.stages[tile.stage].tile
        color: tile.ink; opacity: tile.lit ? 1 : 0.55
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }
    Text {
        objectName: "m2TileLevel_" + tile.stage
        x: 2; y: 34; width: parent.width - 4; height: 13
        horizontalAlignment: Text.AlignHCenter
        text: tile.levelText
        color: tile.reduces && tile.lit ? "#e8b65a" : tile.ink
        opacity: tile.lit ? 1 : 0.45
        font { family: Theme.fontFamily; pixelSize: 10; features: { "tnum": 1 } }
    }
    // The same figure as a bar from the middle, 12 dB to each side.
    Rectangle {
        x: 5; y: 50; width: parent.width - 10; height: 5; radius: 2
        color: "#0d1013"
        Rectangle {
            readonly property real part: tile.lit && isFinite(tile.shown) ? Math.max(-1, Math.min(1, tile.shown / 12)) : 0
            height: parent.height; radius: 2
            width: Math.abs(part) * parent.width / 2
            x: part < 0 ? parent.width / 2 - width : parent.width / 2
            color: tile.reduces ? "#e8b65a" : "#5fb3a1"
        }
    }
    FaceMastering2Button {
        face: tile.face; param: M.onKey(tile.stage)
        x: 4; y: 63; width: 27; height: 19
        textOn: "ON"; textOff: "OFF"; textPx: 9; lamp: "#5fb3a1"
        hint: M.stages[tile.stage].name + (lit ? ": in. Click to take it out" : ": out. Click to put it in")
    }
    FaceMastering2Button {
        face: tile.face; param: M.manualKey(tile.stage)
        x: 33; y: 63; width: 21; height: 19
        textOn: "M"; textOff: "A"; textPx: 9
        hint: lit ? "Manual: Master leaves this stage as you set it. Click to give it back"
                  : "Automatic: Master sets this stage. Click to keep it as it is"
    }
    Tip {
        scale: 1 / tile.face.drawScale
        transformOrigin: Item.Top
        text: (tile.stage + 1) + " " + M.stages[tile.stage].name + "\n" + (tile.reason !== "" ? tile.reason : M.stages[tile.stage].what)
        shown: area.containsMouse
        delay: 500
    }
}
