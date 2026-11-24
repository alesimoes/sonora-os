// SPDX-License-Identifier: GPL-3.0-or-later
//
// RENDER: Offline or Real time (ADR-0305). Offline runs plug-in inserts in
// render hosts when the engine can; it is off, with the reason shown, for a
// source holding an insert that runs in real time only, for an engine that
// cannot run inserts offline, and for one file each. The rule and the state
// live on the window (`owner`: offlineReason, chooseMode).
import QtQuick
import Sonora

Column {
    id: block
    required property var owner
    width: parent.width
    spacing: Theme.space2

    Text {
        text: "RENDER"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }
    Row {
        spacing: Theme.space2
        SButton {
            objectName: "bounceOffline"
            text: "Offline"; implicitWidth: 120
            available: block.owner.offlineAllowed
            active: !block.owner.realTime
            onClicked: block.owner.chooseMode(false)
        }
        SButton {
            objectName: "bounceRealTime"
            text: "Real time"; implicitWidth: 120
            available: block.owner.realTimeAllowed
            active: block.owner.realTime
            onClicked: block.owner.chooseMode(true)
        }
    }
    Text {
        objectName: "bounceModeHelp"
        width: parent.width
        wrapMode: Text.Wrap
        text: "Offline renders the session without playing it and runs plug-in inserts, so no block can be missed. Real time plays the session and records what you hear."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    Text {
        objectName: "bounceRealTimeWhy"
        visible: !block.owner.realTimeAllowed
        width: parent.width
        wrapMode: Text.Wrap
        text: "Real time records the live main mix, so a bus or tracks bounce renders offline only."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    BounceDropoutOption { owner: block.owner }
    Text {
        objectName: "bounceOfflineReason"
        visible: text.length > 0
        width: parent.width
        wrapMode: Text.Wrap
        text: block.owner.offlineReason
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
