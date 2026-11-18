// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bus chooser, opened from an empty send slot or the send window's bus
// button (ADR-0022). Every aux bus is listed; one this send cannot reach
// (itself, a feedback loop, a bus another slot of the strip feeds) is
// dimmed with the reason, never hidden. "New bus" makes the bus and the
// send in one undo step, as Logic makes the aux strip with the bus.
// Opened on a strip's output (ADR-0024), the Master comes first and "New
// bus" is not offered.
// Escape or a click outside closes.
import QtQuick
import Sonora

Item {
    id: chooser
    property SendModel sends: null

    Rectangle {
        anchors.fill: parent
        color: Theme.shadow
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: chooser.sends.closeChooser()
        }
    }

    Rectangle {
        id: panel
        objectName: "sendChooserPanel"
        anchors.centerIn: parent
        width: 300
        height: Math.min(parent.height - 2 * Theme.space4, list.contentHeight + newBus.height + title.height + 4 * Theme.space3)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        focus: chooser.visible
        Keys.onEscapePressed: chooser.sends.closeChooser()

        Text {
            id: title
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
            elide: Text.ElideRight
            text: chooser.sends !== null ? chooser.sends.chooserTitle : ""
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }

        // A device with 20 outputs lists 30 entries and more: it scrolls.
        ListView {
            id: list
            objectName: "sendChoiceList"
            anchors { left: parent.left; right: parent.right; top: title.bottom
                      bottom: newBus.top; margins: Theme.space3 }
            clip: true
            spacing: 1
            boundsBehavior: Flickable.StopAtBounds
            model: chooser.sends !== null ? chooser.sends.chooserItems : []
            delegate: Rectangle {
                required property var modelData
                required property int index
                readonly property bool allowed: modelData.refusal.length === 0
                objectName: "sendChoice" + index
                width: list.width
                // The Out chooser's sections: Output, Bus, Main.
                readonly property string sectionName: modelData.section === "output" ? "Hardware outputs"
                                                      : modelData.section === "bus" ? "Buses"
                                                      : modelData.section === "main" ? "Main" : ""
                // With two or more interfaces the hardware outputs are headed by
                // the interface that owns them (numbers only).
                readonly property string ifaceName: typeof interfaces !== "undefined" && modelData.hw >= 0
                    && interfaces.multiple ? interfaces.outputInterface(modelData.hw) : ""
                readonly property string prevIface: typeof interfaces !== "undefined" && index > 0
                    && list.model[index - 1].hw >= 0 && interfaces.multiple
                    ? interfaces.outputInterface(list.model[index - 1].hw) : ""
                readonly property bool headed: sectionName.length > 0
                    && (index === 0 || list.model[index - 1].section !== modelData.section
                        || (modelData.hw >= 0 && ifaceName !== prevIface))
                readonly property int headH: headed ? 20 : 0
                height: headH + (modelData.refusal.length === 0 ? 20 : 34)
                radius: Theme.radiusSmall
                color: "transparent"
                Text {
                    visible: parent.headed
                    objectName: "sendSection" + modelData.section
                    x: Theme.space2; y: 4
                    text: (parent.sectionName + (parent.ifaceName.length > 0 ? " \u00b7 " + parent.ifaceName : "")).toUpperCase()
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                }
                Rectangle {
                    y: parent.headH
                    width: parent.width
                    height: parent.height - parent.headH
                    radius: Theme.radiusSmall
                    color: parent.allowed && area.containsMouse ? Theme.hover : modelData.current ? Theme.selectionFill : Theme.raised
                    opacity: parent.allowed ? 1.0 : 0.55
                }
                Text {
                    x: Theme.space2; y: headH + 2
                    text: modelData.name
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    visible: !parent.allowed
                    x: Theme.space2; y: headH + 17
                    width: parent.width - 2 * Theme.space2
                    elide: Text.ElideRight
                    text: modelData.refusal
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
                MouseArea {
                    id: area
                    anchors { fill: parent; topMargin: headH }
                    hoverEnabled: true
                    onClicked: chooser.sends.chooseItem(index)
                }
            }
        }
        SButton {
            id: newBus
            objectName: "sendChoiceNew"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.space3 }
            visible: chooser.sends !== null && !chooser.sends.chooserIsOutput
            height: visible ? implicitHeight : 0
            implicitHeight: 24
            bold: false
            fontPx: Theme.textSmall
            text: "New bus"
            onClicked: chooser.sends.choose(-1)
        }
    }
}
