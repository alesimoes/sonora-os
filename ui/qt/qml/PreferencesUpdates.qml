// SPDX-License-Identifier: GPL-3.0-or-later
//
// Preferences > Updates (ADR-0344): Off, Notify or Download in the
// background. Installing always takes a click. What the server sees is
// said here, because it is unavoidable: the address and the time.
import QtQuick
import Sonora

Column {
    id: page
    required property var updates
    spacing: Theme.space2

    Text {
        text: "UPDATES"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    Row {
        spacing: Theme.space1
        Repeater {
            model: [[0, "Off"], [1, "Tell me"], [2, "Download in the background"]]
            SButton {
                required property var modelData
                objectName: "prefUpdateLevel_" + modelData[0]
                enabled: page.updates.configured
                text: modelData[1]; implicitWidth: modelData[0] === 2 ? 200 : 90; implicitHeight: 26
                active: page.updates.level === modelData[0]
                onClicked: page.updates.level = modelData[0]
            }
        }
    }
    Text {
        width: page.width
        wrapMode: Text.Wrap
        text: page.updates.configured
              ? "A check asks the update server for one small signed file. Nothing about you, this computer or your sessions is sent; the server sees only your network address and the time. Sonora never installs without your click."
              : "Updates are not configured for this build."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
