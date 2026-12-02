// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click's strip (ADR-0355): a level fader from -inf to +6 dB, a mute and
// the output it plays on, as a track's, beside the Master. It has no meter,
// pan, inserts or sends: the click has none, and a control that does nothing
// would lie. Shown while the click is on; off, it is a narrow tab that says
// so and turns the click on (the transport's Click button does the same).
//
// Fader: drag (Ctrl for fine), double-click or Alt-click for 0 dB, click the
// readout to type a level. M silences the click without turning it off. The
// Out button opens the list of the Master and the device's outputs.
import QtQuick
import Sonora

Rectangle {
    id: strip
    required property ShellModel shell
    required property ClickModel click
    // The transport's click switch.
    property bool clickOn: false
    // The width the strip has when open.
    property int openWidth: Theme.stripRegular

    objectName: "clickStrip"
    width: clickOn ? openWidth : 22
    color: Theme.panel
    radius: Theme.radius
    border.color: Theme.borderSubtle

    // The marks of the click's own travel: nothing is drawn above +6 dB.
    readonly property var marks: [6, 0, -5, -10, -20, -30, -40, -60]

    // Collapsed: says the click is off and turns it on.
    Item {
        objectName: "clickCollapsed"
        anchors.fill: parent
        visible: !strip.clickOn
        Text {
            anchors.centerIn: parent
            rotation: -90
            width: parent.height
            horizontalAlignment: Text.AlignHCenter
            text: "Click off"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        MouseArea {
            objectName: "clickTurnOn"
            anchors.fill: parent
            onClicked: strip.shell.invoke("transport.toggle_click", -1)
        }
    }

    Item {
        id: body
        objectName: "clickBody"
        anchors.fill: parent
        visible: strip.clickOn

        Rectangle {
            id: band
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
            height: 16
            radius: Theme.radiusSmall
            color: Theme.sunken
            Text {
                anchors.centerIn: parent
                text: "Click"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }

        SButton {
            id: muteButton
            objectName: "clickMute"
            anchors { horizontalCenter: parent.horizontalCenter; top: band.bottom; topMargin: Theme.space2 }
            text: "M"; implicitWidth: 22; implicitHeight: 18; fontPx: Theme.textCaption
            active: strip.click.muted; activeColour: Theme.mute
            onClicked: strip.click.toggleMute()
        }

        Text {
            id: outputHeader
            anchors { left: parent.left; right: parent.right; top: muteButton.bottom
                      topMargin: Theme.space2; leftMargin: Theme.space1 }
            text: "Output"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
        SButton {
            id: outputButton
            objectName: "clickOutput"
            anchors { left: parent.left; right: parent.right; top: outputHeader.bottom
                      leftMargin: Theme.space1; rightMargin: Theme.space1 }
            implicitHeight: 16
            bold: false
            fontPx: Theme.textCaption
            text: strip.click.outputLabel
            activeColour: Theme.caution
            active: strip.click.outputMissing
            tip: strip.click.outputNotice
            onClicked: strip.click.openChooser()
        }

        Item {
            id: faderArea
            objectName: "clickFaderZone"
            anchors { left: parent.left; right: parent.right; top: outputButton.bottom; bottom: readout.top
                      topMargin: Theme.space3; bottomMargin: Theme.space2 }
            readonly property real capH: 26
            readonly property real travel: height - capH

            Repeater {
                model: strip.marks
                Item {
                    id: mark
                    required property int modelData
                    readonly property bool unity: modelData === 0
                    y: faderArea.capH / 2 + (1 - strip.click.position(modelData)) * faderArea.travel
                    Text {
                        x: 2
                        y: -height / 2
                        text: mark.modelData > 0 ? "+" + mark.modelData : mark.modelData
                        color: mark.unity ? Theme.text : Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 }
                               weight: mark.unity ? Font.DemiBold : Font.Normal }
                    }
                    Rectangle {
                        x: slotWell.x - width - 3
                        y: -0.5
                        width: mark.unity ? 8 : 4
                        height: 1
                        color: mark.unity ? Theme.textSecondary : Theme.borderStrong
                    }
                }
            }
            Rectangle {
                id: slotWell
                x: parent.width * 0.5 - width / 2
                y: faderArea.capH / 2
                width: 4
                height: faderArea.travel
                radius: 2
                color: Theme.sunken
                border.color: Theme.borderSubtle
            }
            Rectangle {
                id: cap
                objectName: "clickFaderCap"
                width: Math.min(28, strip.width * 0.36)
                height: faderArea.capH
                x: slotWell.x + slotWell.width / 2 - width / 2
                y: (1 - strip.click.position(strip.click.gainDb)) * faderArea.travel
                radius: Theme.radius
                color: Theme.hover
                border.color: Theme.borderStrong
                Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top; margins: 1 } height: 1; color: Theme.highlight }
                Rectangle { anchors.centerIn: parent; width: parent.width - 6; height: 2; color: Theme.text }
            }
            MouseArea {
                objectName: "clickFader"
                x: slotWell.x - 18; width: 36 + slotWell.width
                height: parent.height
                property real lastY: 0
                onPressed: (m) => {
                    lastY = m.y
                    if (m.modifiers & Qt.AltModifier) strip.click.resetLevel()
                    else strip.click.beginRide()
                }
                onReleased: strip.click.endRide()
                onCanceled: strip.click.endRide()
                onDoubleClicked: strip.click.resetLevel()
                Component.onDestruction: strip.click.endRide()
                onPositionChanged: (m) => {
                    if (!pressed || (m.modifiers & Qt.AltModifier)) return
                    strip.click.faderDrag(m.y - lastY, faderArea.travel, (m.modifiers & Qt.ControlModifier) !== 0)
                    lastY = m.y
                }
            }
        }

        Rectangle {
            id: readout
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: Theme.space2 }
            width: parent.width - 2 * Theme.space1
            height: 18
            radius: Theme.radiusSmall
            color: Theme.sunken
            ValueField {
                id: levelField
                objectName: "clickLevelValue"
                anchors.fill: parent
                shell: strip.shell
                text: strip.click.gainText + " dB"
                textColour: strip.click.muted ? Theme.textTertiary : Theme.text
                onSubmitted: (t) => { if (strip.click.setLevelText(t)) levelField.finish() }
            }
        }
    }
}
