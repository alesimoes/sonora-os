// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Interfaces (ADR-0289): the audio interfaces the engine runs at
// once. One row each: "Interface N", its state (Master, Follower, Locked,
// Locking, Pinned, Lost), latency in frames and milliseconds, drift in ppm
// and the clock master's radio. A refusal and the reason Record would be
// refused are held in the panel. Numbers only; a unit key never shows.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property QtObject ifaces
    property Item mover: win

    width: 620
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: ifaces.open

    MouseArea { anchors.fill: parent }

    function stateColour(key) {
        return key === "lost" ? Theme.alarm : key === "locking" ? Theme.textSecondary : Theme.text
    }

    DialogColumn {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        room: win.mover.parent
        mover: win.mover

        head: Item {
            width: parent.width
            height: 22
            MouseArea {
                anchors.fill: parent
                property point grab
                onPressed: (m) => grab = Qt.point(m.x, m.y)
                onPositionChanged: (m) => {
                    const room = win.mover.parent
                    win.mover.x = Math.max(0, Math.min(room.width - win.width, win.mover.x + m.x - grab.x))
                    win.mover.y = Math.max(0, Math.min(room.height - win.height, win.mover.y + m.y - grab.y))
                }
            }
            Text {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                text: "Interfaces"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "interfacesRefresh"
                anchors { right: close.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                text: "Refresh"; implicitHeight: 20; fontPx: Theme.textSmall; bold: false
                available: win.ifaces.available
                onClicked: win.ifaces.refresh()
            }
            SButton {
                id: close
                objectName: "interfacesClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.ifaces.open = false
            }
        }

        Text {
            objectName: "interfacesNone"
            visible: win.ifaces.rows.length === 0
            width: parent.width
            wrapMode: Text.Wrap
            text: !win.ifaces.available ? "This engine runs one audio interface."
                  : win.ifaces.reported ? "No audio interface is open."
                  : "Waiting for the engine's interfaces"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        Text {
            visible: win.ifaces.rows.length > 0
            text: "CLOCK MASTER: " + win.ifaces.masterName.toUpperCase()
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
            objectName: "interfacesMasterName"
        }

        Repeater {
            model: win.ifaces.rows
            Rectangle {
                id: row
                required property var modelData
                required property int index
                objectName: "interfaceRow" + index
                width: parent.width
                height: 52
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.borderSubtle
                opacity: modelData.state === "lost" ? 0.7 : 1.0

                // The clock master's radio: choosing it asks the engine, which
                // refuses while a take records; the row follows the engine.
                SButton {
                    objectName: "interfaceMaster" + row.index
                    x: Theme.space2; y: 6
                    implicitWidth: 74; implicitHeight: 22
                    bold: false; fontPx: Theme.textCaption
                    text: row.modelData.master ? "● Master" : "○ Master"
                    active: row.modelData.master
                    available: row.modelData.master || row.modelData.canMaster
                    onClicked: if (!row.modelData.master) win.ifaces.setMaster(row.modelData.unitKey)
                }
                Text {
                    objectName: "interfaceName" + row.index
                    x: 90; y: 6
                    text: row.modelData.name + "   " + row.modelData.channels
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
                Text {
                    objectName: "interfaceState" + row.index
                    anchors { right: parent.right; rightMargin: Theme.space2 }
                    y: 6
                    text: row.modelData.stateText
                    color: win.stateColour(row.modelData.state)
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
                Text {
                    objectName: "interfaceLatency" + row.index
                    x: 90; y: 28
                    width: parent.width - 90 - 190
                    elide: Text.ElideRight
                    text: row.modelData.latency + "  (" + row.modelData.latencyKind + ")"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
                }
                Text {
                    objectName: "interfaceDrift" + row.index
                    anchors { right: measure.left; rightMargin: Theme.space2 }
                    y: 30
                    visible: row.modelData.drift.length > 0
                    text: "drift " + row.modelData.drift + "   xruns " + row.modelData.xruns
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
                }
                SButton {
                    id: measure
                    objectName: "interfaceMeasure" + row.index
                    anchors { right: parent.right; rightMargin: Theme.space2 }
                    y: 26
                    implicitWidth: 64; implicitHeight: 20
                    bold: false; fontPx: Theme.textCaption
                    text: "Measure"
                    available: win.ifaces.available && row.modelData.state !== "lost"
                    onClicked: win.ifaces.measure(row.modelData.unitKey)
                }
            }
        }

        // Held until the next command: a refused master change, a take being
        // recorded, a failed measure.
        foot: [
        Rectangle {
            objectName: "interfacesRefusal"
            visible: win.ifaces.refusal.length > 0
            width: parent.width
            height: refusalText.implicitHeight + 2 * Theme.space2
            radius: Theme.radiusSmall
            color: Theme.raised
            border.color: Theme.alarm
            Text {
                id: refusalText
                anchors { left: parent.left; right: dismiss.left; verticalCenter: parent.verticalCenter; margins: Theme.space2 }
                wrapMode: Text.Wrap
                text: win.ifaces.refusal
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            SButton {
                id: dismiss
                objectName: "interfacesRefusalClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter; margins: Theme.space2 }
                implicitWidth: 22; implicitHeight: 22
                text: "×"
                onClicked: win.ifaces.dismissRefusal()
            }
        },
        // Why Record would be refused now, said before the operator asks.
        Text {
            objectName: "interfacesArmHint"
            visible: win.ifaces.armHint.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: win.ifaces.armHint
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        ]

        // Tracks whose interface is not here: input none until it returns.
        Repeater {
            model: win.ifaces.unassigned
            Column {
                id: gone
                required property var modelData
                required property int index
                objectName: "interfaceUnassigned" + index
                width: parent.width
                spacing: 2
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: gone.modelData.label + ": " + gone.modelData.tracks.join(", ")
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
                Text {
                    objectName: "interfaceUnassignedReason" + gone.index
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: gone.modelData.reason
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
        }
    }
}
