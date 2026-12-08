// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Listen on Phone (ADR-0361 section 4): one switch, off whenever
// Sonora starts. On, it shows the address and its QR code for a phone on the
// same network, how many phones listen, and whether there is audio to hear.
// During a take the phone's button is locked; the engine refuses it anyway.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property var phone
    property Item mover: win

    width: 420
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: phone.open

    MouseArea { anchors.fill: parent }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    component Line: Text {
        width: parent.width
        wrapMode: Text.WordWrap
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        spacing: Theme.space2

        Item {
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
                text: "Listen on Phone"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "phoneClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.phone.open = false
            }
        }

        Line { text: "Hear the monitor output on a phone's browser, on the same network as this computer." }

        Row {
            spacing: Theme.space2
            SButton {
                objectName: "phoneSwitch"
                text: win.phone.on ? "On" : "Off"
                implicitWidth: 72; implicitHeight: 26
                active: win.phone.on
                onClicked: win.phone.on = !win.phone.on
            }
            Text {
                objectName: "phoneStatus"
                anchors.verticalCenter: parent.verticalCenter
                text: !win.phone.on ? "Off"
                      : !win.phone.ready ? "Starting…"
                      : (win.phone.listeners === 1 ? "1 phone listening" : win.phone.listeners + " phones listening")
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }

        Text {
            objectName: "phoneProblem"
            visible: win.phone.problem !== ""
            width: parent.width
            text: win.phone.problem
            wrapMode: Text.WordWrap
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }

        Column {
            visible: win.phone.on && win.phone.ready
            width: parent.width
            spacing: Theme.space2

            // Above the code: a phone about to hear nothing must be told first.
            Line {
                objectName: "phoneAudio"
                text: win.phone.audio ? "Audio: the monitor output."
                      : "No sound: Sonora cannot reach the engine's monitor output, so a phone will hear nothing. The engine must be running on JACK or PipeWire, and Sonora started from its icon or the sonora command."
                color: win.phone.audio ? Theme.textSecondary : Theme.caution
            }

            Canvas {
                id: qr
                objectName: "phoneQr"
                readonly property int modules: win.phone.qrSize
                readonly property string bits: win.phone.qrModules
                anchors.horizontalCenter: parent.horizontalCenter
                width: 200; height: 200
                onBitsChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.fillStyle = "#ffffff"
                    ctx.fillRect(0, 0, width, height)
                    if (modules === 0) return
                    // Four modules of quiet zone on every side, as the standard asks.
                    const cell = Math.floor(width / (modules + 8))
                    const offset = Math.floor((width - cell * modules) / 2)
                    ctx.fillStyle = "#000000"
                    for (let y = 0; y < modules; ++y)
                        for (let x = 0; x < modules; ++x)
                            if (bits.charAt(y * modules + x) === "1")
                                ctx.fillRect(offset + x * cell, offset + y * cell, cell, cell)
                }
            }
            TextEdit {
                objectName: "phoneUrl"
                width: parent.width
                horizontalAlignment: TextEdit.AlignHCenter
                text: win.phone.url
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "phoneNewAddress"
                anchors.horizontalCenter: parent.horizontalCenter
                text: "New address"
                implicitWidth: 120; implicitHeight: 24
                onClicked: win.phone.newAddress()
            }
        }

        Line {
            text: "Use it on a network you trust: anyone on it who sees the address can listen. It stops working when you switch this off or quit Sonora. The address stays the same, so a phone's shortcut keeps working; New address cuts off every phone that has the old one."
        }
    }
}
