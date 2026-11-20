// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bell's popover: every current message, then the recent ones already
// gone, with Dismiss, Dismiss all and Copy. Compact, under the toolbar.
import QtQuick
import Sonora

Rectangle {
    id: center
    required property NotificationFeed feed
    // A missing-file entry's buttons (ADR-0301); the layer owns the model.
    signal locateRequested(string text)
    signal skipRequested(string text)

    width: 400
    height: Math.min(420, header.height + list.contentHeight + 3 * Theme.space2)
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    Row {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2; leftMargin: Theme.space3 }
        height: 22
        spacing: Theme.space2
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - dismissAll.width - clearRecent.width - 2 * parent.spacing
            text: "Notifications"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
        }
        SButton {
            id: dismissAll
            objectName: "dismissAllNotifications"
            anchors.verticalCenter: parent.verticalCenter
            text: "Dismiss all"
            available: center.feed.heldCount > 0 || center.feed.toasts.length > 0
            implicitHeight: 18
            fontPx: Theme.textCaption
            onClicked: center.feed.dismissAll()
        }
        SButton {
            id: clearRecent
            objectName: "clearRecentNotifications"
            anchors.verticalCenter: parent.verticalCenter
            text: "Clear"
            implicitHeight: 18
            fontPx: Theme.textCaption
            onClicked: center.feed.clearRecent()
        }
    }

    Text {
        visible: center.feed.entries.length === 0
        anchors { left: parent.left; top: header.bottom; margins: Theme.space3 }
        text: "Nothing to report."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    ListView {
        id: list
        objectName: "notificationList"
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; margins: Theme.space2 }
        clip: true
        spacing: Theme.space1
        model: center.feed.entries
        boundsBehavior: Flickable.StopAtBounds
        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property color tone: modelData.severity === 2 ? Theme.alarm
                                        : modelData.severity === 1 ? Theme.caution : Theme.accent
            width: ListView.view.width
            height: rowText.implicitHeight + 2 * Theme.space2
            radius: Theme.radiusSmall
            color: modelData.active ? Theme.raised : "transparent"
            opacity: modelData.active ? 1.0 : 0.6
            Rectangle {
                id: rowDot
                anchors { left: parent.left; leftMargin: Theme.space2; top: parent.top; topMargin: Theme.space2 + 3 }
                width: 8; height: 8; radius: 4
                color: row.tone
            }
            Text {
                id: rowText
                anchors {
                    left: rowDot.right; leftMargin: Theme.space2
                    right: buttons.left; rightMargin: Theme.space2
                    top: parent.top; topMargin: Theme.space2
                }
                text: row.modelData.text + (row.modelData.count > 1 ? "  ×" + row.modelData.count : "")
                wrapMode: Text.Wrap
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                id: buttons
                anchors { right: parent.right; rightMargin: Theme.space2; top: parent.top; topMargin: Theme.space1 }
                spacing: Theme.space1
                SButton {
                    objectName: "locateMissing"
                    visible: row.modelData.active && row.modelData.key === "missing-media"
                    text: "Locate..."
                    implicitHeight: 18
                    fontPx: Theme.textCaption
                    bold: false
                    onClicked: center.locateRequested(row.modelData.text)
                }
                SButton {
                    objectName: "skipMissing"
                    visible: row.modelData.active && row.modelData.key === "missing-media"
                    text: "Skip"
                    implicitHeight: 18
                    fontPx: Theme.textCaption
                    bold: false
                    onClicked: center.skipRequested(row.modelData.text)
                }
                SButton {
                    objectName: "copyNotification"
                    text: "Copy"
                    implicitHeight: 18
                    fontPx: Theme.textCaption
                    bold: false
                    onClicked: center.feed.copy(row.modelData.id)
                }
                SButton {
                    objectName: "dismissNotification"
                    visible: row.modelData.active
                    text: "Dismiss"
                    implicitHeight: 18
                    fontPx: Theme.textCaption
                    bold: false
                    onClicked: center.feed.dismiss(row.modelData.id)
                }
            }
        }
    }
}
