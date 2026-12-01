// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's tips (finisher_tips_controller.h): what to fix in the mix,
// most pressing first. A pill in the corner while folded ("Finisher tips 3"),
// a short list when open: the strip it is about, the suggestion, the dB it
// proposes, and Show, which takes the operator to that strip's plug-in.
// Shown only while a Finisher is in the session and publishing; the panel
// never changes the mix by itself.
import QtQuick
import Sonora

Item {
    id: panel
    // The FinisherTipsController, or null where it is not wired.
    property var tips: null
    // Emitted after the controller's own showRequested, for the window to act on.
    signal showStrip(int strip, int slot, bool isTrack)

    readonly property bool live: tips !== null && tips.available
    readonly property int rowCount: live ? tips.count : 0
    // Folded, the pill is furniture: it must not read as an open window, or
    // the Edit and Mix windows would ignore the wheel (zoom, scroll) under it.
    // The open list is a panel, and counts (OverlayWatch.qml).
    readonly property bool notAnOverlay: !(live && tips.expanded)
    visible: live
    implicitWidth: live && tips.expanded ? 420 : pill.implicitWidth
    implicitHeight: live && tips.expanded ? list.implicitHeight : pill.implicitHeight
    width: implicitWidth
    height: implicitHeight

    Connections {
        target: panel.tips
        function onShowRequested(strip, slot, isTrack) { panel.showStrip(strip, slot, isTrack) }
    }

    // Folded: one line that says how many tips wait.
    Rectangle {
        id: pill
        objectName: "finisherTipsPill"
        visible: panel.live && !panel.tips.expanded
        implicitWidth: pillText.implicitWidth + 2 * Theme.space2
        implicitHeight: 24
        width: implicitWidth
        height: implicitHeight
        radius: Theme.radius
        color: pillArea.containsMouse ? Theme.hover : Theme.raised
        border.color: panel.rowCount > 0 ? Theme.accent : Theme.borderSubtle
        Text {
            id: pillText
            anchors.centerIn: parent
            text: panel.live ? panel.tips.title + (panel.rowCount > 0 ? "  " + panel.rowCount : "") : ""
            color: panel.rowCount > 0 ? Theme.text : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        MouseArea {
            id: pillArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: panel.tips.expanded = true
        }
    }

    // Open: the list.
    Rectangle {
        id: list
        objectName: "finisherTipsList"
        visible: panel.live && panel.tips.expanded
        width: 420
        implicitHeight: column.implicitHeight + 2 * Theme.space2
        height: implicitHeight
        radius: Theme.radius
        color: Theme.raised
        border.color: Theme.borderStrong

        Column {
            id: column
            x: Theme.space2
            y: Theme.space2
            width: parent.width - 2 * Theme.space2
            spacing: Theme.space2

            Item {
                width: parent.width
                height: 20
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: panel.live ? panel.tips.title : ""
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; bold: true }
                }
                SButton {
                    objectName: "finisherTipsFold"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    height: 20
                    text: "–"
                    onClicked: panel.tips.expanded = false
                }
            }

            Text {
                objectName: "finisherTipsEmpty"
                visible: panel.rowCount === 0
                width: parent.width
                text: panel.live ? panel.tips.emptyText : ""
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }

            Repeater {
                model: panel.live ? panel.tips.tips : []
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "finisherTip_" + index
                    width: column.width
                    height: body.implicitHeight + Theme.space2
                    radius: Theme.radius
                    color: Theme.sunken
                    border.color: Theme.borderSubtle

                    Column {
                        id: body
                        x: Theme.space2
                        y: Theme.space2 / 2
                        width: parent.width - 2 * Theme.space2 - showButton.width - Theme.space2
                        spacing: 2
                        Row {
                            spacing: Theme.space2
                            Text {
                                objectName: "finisherTipTarget_" + row.index
                                text: row.modelData.target
                                color: row.modelData.onMaster ? Theme.accent : Theme.text
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; bold: true }
                            }
                            Text {
                                objectName: "finisherTipAmount_" + row.index
                                visible: row.modelData.hasAmount
                                text: "~" + Number(row.modelData.amountDb).toLocaleString(Qt.locale(panel.tips.language), "f",
                                                                                         row.modelData.amountDb % 1 === 0 ? 0 : 1) + " dB"
                                color: Theme.textSecondary
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                            }
                        }
                        Text {
                            objectName: "finisherTipText_" + row.index
                            width: parent.width
                            text: row.modelData.text
                            color: Theme.textSecondary
                            wrapMode: Text.WordWrap
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                    }
                    SButton {
                        id: showButton
                        objectName: "finisherTipShow_" + row.index
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.space2
                        anchors.verticalCenter: parent.verticalCenter
                        width: 72
                        height: 22
                        visible: row.modelData.canShow
                        text: panel.tips.showLabel
                        onClicked: panel.tips.show(row.index)
                    }
                }
            }
        }
    }
}
