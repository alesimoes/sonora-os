// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer's shape panel (docs/design/guitar-layer.md §3): a rack of
// trim knobs on a warm dark plate with cream legends. Every value is the
// controller's; a knob sends the new value, a double-click its default.
import QtQuick
import Sonora

Rectangle {
    id: panel
    required property var controller
    readonly property var gl: controller
    readonly property var s: gl.view.settings
    readonly property color plate: "#2B2724"
    readonly property color cream: "#E8DFC8"
    property bool asking: false

    // name, legend, min, max, default, log scale, unit format
    readonly property var knobs: [
        { key: "level", legend: "LEVEL", lo: -40, hi: 0, def: -12, log: false, fmt: (v) => v.toFixed(1) + " dB" },
        { key: "lowCut", legend: "LOW CUT", lo: 20, hi: 1000, def: 250, log: true, fmt: (v) => Math.round(v) + " Hz" },
        { key: "presence", legend: "PRESENCE", lo: -12, hi: 12, def: 0, log: false, fmt: (v) => (v >= 0 ? "+" : "") + v.toFixed(1) + " dB" },
        { key: "air", legend: "AIR", lo: -12, hi: 12, def: 0, log: false, fmt: (v) => (v >= 0 ? "+" : "") + v.toFixed(1) + " dB" },
        { key: "pluck", legend: "PLUCK", lo: 0, hi: 1, def: 0.5, log: false, fmt: (v) => Math.round(v * 100) + " %" },
        { key: "decay", legend: "DECAY", lo: 0, hi: 1, def: 0.5, log: false, fmt: (v) => Math.round(v * 100) + " %" },
        { key: "threshold", legend: "THRESHOLD", lo: 0, hi: 1, def: 0.6, log: false, fmt: (v) => v.toFixed(2) },
        { key: "fizzTolerance", legend: "FIZZ TOL", lo: 0.25, hi: 6, def: 1.0, log: false, fmt: (v) => v.toFixed(2) + " dB" }
    ]

    function toPos(k, v) {
        return k.log ? Math.log(v / k.lo) / Math.log(k.hi / k.lo) : (v - k.lo) / (k.hi - k.lo)
    }
    function fromPos(k, p) {
        return k.log ? k.lo * Math.pow(k.hi / k.lo, p) : k.lo + p * (k.hi - k.lo)
    }

    color: plate
    radius: Theme.radiusSmall
    border.color: Theme.borderSubtle

    Grid {
        id: grid
        anchors { top: parent.top; horizontalCenter: parent.horizontalCenter; topMargin: Theme.space2 }
        columns: 2
        columnSpacing: Theme.space3
        rowSpacing: Theme.space2
        Repeater {
            model: panel.knobs
            Column {
                required property var modelData
                readonly property var k: modelData
                spacing: 2
                Knob {
                    objectName: "guitarLayerKnob_" + parent.k.key
                    anchors.horizontalCenter: parent.horizontalCenter
                    diameter: 44
                    position: panel.toPos(parent.k, panel.s[parent.k.key])
                    defaultPosition: panel.toPos(parent.k, parent.k.def)
                    accessibleName: parent.k.legend
                    valueText: parent.k.fmt(panel.s[parent.k.key])
                    onMoved: (p) => panel.gl.setSetting(parent.k.key, panel.fromPos(parent.k, p))
                    onReset: panel.gl.setSetting(parent.k.key, parent.k.def)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: parent.k.legend
                    color: panel.cream
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 1.1 }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: parent.k.fmt(panel.s[parent.k.key])
                    color: panel.cream
                    opacity: 0.7
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
                }
            }
        }
    }

    Column {
        anchors { top: grid.bottom; left: parent.left; right: parent.right; margins: Theme.space2 }
        spacing: Theme.space1
        Text {
            text: "REFERENCE"
            color: panel.cream
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 1.1 }
        }
        Text {
            width: parent.width
            elide: Text.ElideMiddle
            text: panel.s.reference.length > 0 ? panel.s.reference : "none: +2 dB presence, +1 dB air over the guitar"
            color: panel.cream
            opacity: 0.8
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            spacing: Theme.space1
            SButton {
                objectName: "guitarLayerChooseReference"
                width: 80
                text: "Choose..."
                onClicked: panel.asking = true
            }
            SButton {
                objectName: "guitarLayerClearReference"
                width: 60
                text: "None"
                available: panel.s.reference.length > 0
                onClicked: panel.gl.setReference("")
            }
        }
        Rectangle {   // the path field: the appliance has no file manager
            visible: panel.asking
            width: parent.width
            height: visible ? 26 : 0
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.accent
            TextInput {
                id: pathField
                objectName: "guitarLayerPathField"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                onAccepted: { panel.gl.setReference(text); panel.asking = false }
            }
        }
    }

    DropArea {
        anchors.fill: parent
        onDropped: (d) => { if (d.hasUrls && d.urls.length > 0) panel.gl.setReference(d.urls[0].toString()) }
    }
}
