// SPDX-License-Identifier: GPL-3.0-or-later
//
// The top of the console strip (ADR-0387): the input trim, a value dragged
// up or down (Ctrl for fine, Alt-click for 0 dB), and the phase switch.
// Side by side over the filters on a Mix strip; `stacked`, the switch over
// the value, as one more unit of the Edit header's row.
import QtQuick
import Sonora

Item {
    id: stage
    // TrackFilterModel and its row for this track, or null.
    property var filters: null
    property var info: null
    property int track: -1
    property bool stacked: false
    readonly property real trimDb: info === null ? 0 : info.trimDb
    readonly property bool inverted: info !== null && info.inverted === true
    readonly property bool frozen: info !== null && info.frozen === true

    implicitWidth: 48
    implicitHeight: stacked ? 36 : 15

    SButton {
        id: flip
        objectName: "stripPolarity" + stage.track
        x: stage.stacked ? 0 : stage.width - width
        y: 0
        width: stage.stacked ? 26 : 18
        height: stage.stacked ? 16 : 15
        fontPx: Theme.textCaption
        text: "ø"
        active: stage.inverted
        activeColour: Theme.caution
        available: !stage.frozen
        tip: (stage.inverted ? "Phase inverted" : "Phase normal") + ", click to flip"
        onClicked: stage.filters.togglePolarity(stage.track)
    }
    Rectangle {
        id: trim
        objectName: "stripTrim" + stage.track
        x: 0
        y: stage.stacked ? 18 : 0
        width: stage.stacked ? stage.width : stage.width - flip.width - 2
        height: stage.stacked ? 16 : 15
        radius: Theme.radiusSmall
        color: Theme.sunken
        opacity: stage.frozen ? 0.45 : 1.0
        border { width: 1; color: stage.trimDb !== 0 ? Theme.accent : Theme.borderSubtle }
        Text {
            anchors.centerIn: parent
            text: stage.info === null ? ""
                  : trim.width < 44 ? stage.info.trimText.split(" ")[0] : stage.info.trimText
            color: stage.trimDb !== 0 ? Theme.text : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            property real lastY: 0
            property real db: 0
            onPressed: (mouse) => {
                if ((mouse.modifiers & Qt.AltModifier) !== 0) stage.filters.setTrim(stage.track, 0)
                lastY = mouse.y
                db = stage.trimDb
            }
            onPositionChanged: (mouse) => {
                if (!pressed || (mouse.modifiers & Qt.AltModifier) !== 0) return
                db += (lastY - mouse.y) * ((mouse.modifiers & Qt.ControlModifier) !== 0 ? 0.05 : 0.25)
                db = Math.max(-24, Math.min(24, db))
                lastY = mouse.y
                stage.filters.setTrim(stage.track, db)
            }
        }
        Tip {
            text: "Input trim, before the filters and inserts. Drag; Ctrl fine; Alt-click 0 dB"
            shown: area.containsMouse && !area.pressed
            delay: 700
        }
    }
}
