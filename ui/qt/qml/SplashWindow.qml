// SPDX-License-Identifier: GPL-3.0-or-later
//
// The launch window (boot_splash.h), until the application has drawn its first
// frame: the artwork, which carries the logo and the name, with the current
// step, the version and the bar drawn over it in the artwork's own pixels.
import QtQuick
import Sonora

Rectangle {
    id: page
    property string version
    property string stage
    // 0 to 1.
    property real progress: 0
    width: 960
    height: 573
    color: Theme.window
    signal clicked()

    MouseArea {
        anchors.fill: parent
        onClicked: page.clicked()
    }

    // Never over 960 wide: under --kiosk the window can be the whole screen.
    Item {
        id: art
        objectName: "splashArt"
        // By width alone: 860 at this factor is a third of a pixel over 573.
        readonly property real factor: Math.min(1, page.width / 960, page.height / 573) * 960 / width
        width: 1440
        height: 860
        x: Math.round((page.width - width * factor) / 2)
        y: Math.round((page.height - height * factor) / 2)
        transformOrigin: Item.TopLeft
        scale: factor

        Image {
            objectName: "splashImage"
            anchors.fill: parent
            source: "../assets/splash.png"
            smooth: true
            mipmap: true
        }
        Text {
            objectName: "splashStage"
            x: 68
            y: 778
            width: versionText.x - x - Theme.space4
            height: 22
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: page.stage
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: 17; weight: Font.Medium }
        }
        Text {
            id: versionText
            objectName: "splashVersion"
            x: 1372 - width
            y: 778
            height: 22
            verticalAlignment: Text.AlignVCenter
            text: "Version " + page.version
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: 14 }
        }
        Rectangle {
            objectName: "splashTrack"
            x: 68
            y: 814
            width: 1304
            height: 4
            radius: 2
            color: Theme.borderSubtle
            Rectangle {
                objectName: "splashFill"
                width: parent.width * Math.max(0, Math.min(1, page.progress))
                height: parent.height
                radius: parent.radius
                color: Theme.brand
            }
        }
    }
}
