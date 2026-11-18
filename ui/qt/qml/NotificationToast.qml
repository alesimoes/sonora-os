// SPDX-License-Identifier: GPL-3.0-or-later
//
// One toast: a compact card in the corner stack, never a full-width bar.
// Severity is a stripe and a glyph; a repeat is a count on the card, not a
// second card. Info toasts leave by themselves (NotificationFeed); a
// warning or an error stays until its x, which asks the notice's owner.
import QtQuick
import Sonora

Rectangle {
    id: toast
    property string text
    property int severity: 0          // NotificationFeed.Info / Warning / Error
    property int count: 1
    // Empty: the close cross. Otherwise a word button (Cancel on a running
    // render) that does what its owner says instead of dismissing.
    property string actionText: ""
    property string actionName: "dismissToast"
    property string textName: ""
    signal dismissed()
    signal action()

    readonly property color tone: severity === 2 ? Theme.alarm
                                : severity === 1 ? Theme.caution : Theme.accent

    width: 360
    height: Math.max(36, body.implicitHeight + 2 * Theme.space2)
    radius: Theme.radius
    color: Theme.raised
    border.color: severity === 2 ? Theme.alarm : Theme.borderStrong

    // A click on the card is not a click on the timeline under it.
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    Rectangle {
        id: stripe
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 1 }
        width: 3
        radius: 1
        color: toast.tone
    }
    Rectangle {
        id: glyph
        anchors { left: stripe.right; leftMargin: Theme.space2; top: parent.top; topMargin: Theme.space2 }
        width: 16; height: 16; radius: 8
        color: "transparent"
        border.color: toast.tone
        Text {
            anchors.centerIn: parent
            text: toast.severity === 0 ? "i" : "!"
            color: toast.tone
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
        }
    }
    Text {
        id: body
        objectName: toast.textName
        anchors {
            left: glyph.right; leftMargin: Theme.space2
            right: countBadge.visible ? countBadge.left : closer.left; rightMargin: Theme.space2
            verticalCenter: parent.verticalCenter
        }
        text: toast.text
        wrapMode: Text.Wrap
        maximumLineCount: 4
        elide: Text.ElideRight
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Rectangle {
        id: countBadge
        objectName: "toastCount"
        visible: toast.count > 1
        anchors { right: closer.left; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
        width: countText.implicitWidth + 2 * Theme.space1
        height: 16
        radius: 8
        color: Theme.sunken
        Text {
            id: countText
            anchors.centerIn: parent
            text: "×" + toast.count
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold; features: { "tnum": 1 } }
        }
    }
    SButton {
        id: closer
        objectName: toast.actionName
        anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
        text: toast.actionText.length > 0 ? toast.actionText : "×"
        implicitHeight: 18
        fontPx: Theme.textCaption
        onClicked: toast.actionText.length > 0 ? toast.action() : toast.dismissed()
    }
}
