// SPDX-License-Identifier: GPL-3.0-or-later
//
// The toolbar's right end: the standing condition as a chip, and the bell
// with the count of held warnings and errors. Self-contained so that it
// moves into whichever toolbar hosts it (today the transport bar's right
// end; the compact toolbar's trailing slot when that lands, ADR-0250).
import QtQuick
import Sonora

Row {
    id: indicators
    required property ShellModel shell
    required property NotificationFeed feed
    property bool centerOpen: false
    signal bellClicked()

    spacing: Theme.space2

    // The old banner's order: why the link is down first when it is known,
    // then the engine's own reason, then the rendering path.
    StatusChip {
        id: condition
        objectName: "banner"
        textName: "bannerText"
        anchors.verticalCenter: parent.verticalCenter
        visible: indicators.shell.alertText.length > 0 || indicators.shell.softwareRendering
                 || !indicators.shell.engineAlive
        severity: !indicators.shell.engineAlive || indicators.shell.alertText.length > 0
                  || !indicators.shell.metersAvailable ? 2 : 1
        label: !indicators.shell.engineAlive ? "Engine offline"
             : indicators.shell.alertText.length > 0 ? indicators.shell.alertText
             : !indicators.shell.metersAvailable ? "No GPU" : "Software rendering"
        fullText: !indicators.shell.engineAlive && indicators.shell.linkErrorText.length > 0
                  ? indicators.shell.linkErrorText + ". Meters show no data; nothing on this screen is current."
                  : indicators.shell.alertText.length > 0
                  ? indicators.shell.alertText
                  : !indicators.shell.engineAlive
                  ? "The engine is not responding. Meters show no data; nothing on this screen is current."
                  : !indicators.shell.metersAvailable
                  ? "No GPU scene graph: meters and the timeline cannot be drawn on this rendering path. This machine is not fit for the job (ADR-0006)."
                  : "Software rendering: no usable GPU driver. Not a supported configuration (ADR-0006); the interface costs CPU the audio needs."
    }

    Rectangle {
        id: bell
        objectName: "notificationBell"
        anchors.verticalCenter: parent.verticalCenter
        width: 28; height: 24
        radius: Theme.radius
        readonly property color tone: indicators.feed.worst === 2 ? Theme.alarm
                                    : indicators.feed.worst === 1 ? Theme.caution : Theme.textSecondary
        color: indicators.centerOpen ? Theme.hover : bellMouse.containsMouse ? Theme.raised : "transparent"
        border.color: indicators.centerOpen ? Theme.borderStrong : "transparent"

        Canvas {
            id: bellIcon
            anchors.centerIn: parent
            width: 14; height: 14
            property color ink: bell.tone
            onInkChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                c.fillStyle = ink
                c.beginPath()
                c.moveTo(7, 1)
                c.bezierCurveTo(3.2, 1, 2.6, 4.5, 2.6, 7)
                c.lineTo(2.6, 9.4)
                c.lineTo(1, 11)
                c.lineTo(13, 11)
                c.lineTo(11.4, 9.4)
                c.lineTo(11.4, 7)
                c.bezierCurveTo(11.4, 4.5, 10.8, 1, 7, 1)
                c.closePath()
                c.fill()
                c.beginPath()
                c.arc(7, 12, 1.8, 0, Math.PI)
                c.fill()
            }
        }
        Rectangle {
            objectName: "notificationBadge"
            visible: indicators.feed.heldCount > 0
            anchors { right: parent.right; top: parent.top; rightMargin: -2; topMargin: -3 }
            width: Math.max(14, badgeText.implicitWidth + 6)
            height: 14
            radius: 7
            color: indicators.feed.worst === 2 ? Theme.alarm : Theme.caution
            Text {
                id: badgeText
                objectName: "notificationBadgeText"
                anchors.centerIn: parent
                text: indicators.feed.heldCount > 99 ? "99+" : indicators.feed.heldCount
                color: Theme.textOnAccent
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; features: { "tnum": 1 } }
            }
        }
        MouseArea {
            id: bellMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: indicators.bellClicked()
        }
    }
}
