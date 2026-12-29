// SPDX-License-Identifier: GPL-3.0-or-later
//
// The launch window (boot_splash.h): the card alone, until the application
// has drawn its first frame.
import QtQuick
import Sonora

Rectangle {
    id: page
    property alias productName: card.productName
    property alias version: card.version
    property alias stage: card.stage
    property alias progress: card.progress
    width: 560
    height: 280
    color: Theme.window

    LoadingCard {
        id: card
        anchors.centerIn: parent
        width: Math.min(560, page.width)
    }
}
