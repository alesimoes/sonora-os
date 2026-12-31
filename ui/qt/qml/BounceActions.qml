// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's pinned foot: progress, Bounce / Cancel / Dismiss and a
// refusal. Outside the scrolling options, so none of it can be out of reach.
import QtQuick
import Sonora

Column {
    id: actions
    required property var owner
    spacing: Theme.space2

    function start() {
        if (owner.sourced) {
            owner.shell.startBounceFrom(owner.realTime, owner.file, owner.bits, owner.rate,
                                        owner.dither, owner.normalise && !owner.eachOn,
                                        owner.targetLufs, owner.nameInput.text,
                                        owner.file === "mp3" ? owner.mp3Kbps : owner.kbps,
                                        owner.file === "mp3" ? owner.mp3Vbr : -1,
                                        owner.sourceKind, owner.sourceIds(), owner.each,
                                        owner.range.start, owner.range.end, owner.range.preroll)
        } else {
            owner.shell.startBounce(owner.realTime, owner.file, owner.bits, owner.rate,
                                    owner.dither, owner.normalise, owner.targetLufs,
                                    owner.nameInput.text, owner.kbps, owner.range.start,
                                    owner.range.end, owner.range.preroll)
        }
        owner.nameInput.focus = false
    }

    Rectangle {
        objectName: "bounceProgress"
        visible: actions.owner.shell.bounceState === 0
        width: parent.width
        height: 8
        radius: 4
        color: Theme.sunken
        border.color: Theme.borderSubtle
        Rectangle {
            width: Math.max(0, parent.width * actions.owner.shell.bounceProgress)
            height: parent.height
            radius: 4
            color: Theme.accent
        }
    }
    Text {
        objectName: "bounceSpeed"
        visible: actions.owner.shell.bounceState === 0 && text.length > 0
        width: parent.width
        horizontalAlignment: Text.AlignRight
        text: actions.owner.speedText()
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }
    Row {
        spacing: Theme.space2
        SButton {
            primary: true
            objectName: "bounceStart"
            text: actions.owner.realTime ? "Bounce in real time" : "Bounce"
            implicitWidth: actions.owner.realTime ? 160 : 96
            available: actions.owner.shell.bounceAvailable && !actions.owner.shell.bounceRunning
                       && actions.owner.sourceReady() && actions.owner.range.ok
                       && (actions.owner.realTime || actions.owner.offlineAllowed)
            onClicked: actions.start()
        }
        SButton {
            objectName: "bounceCancel"
            text: "Cancel"; implicitWidth: 80
            available: actions.owner.shell.bounceRunning
            onClicked: actions.owner.shell.cancelBounce()
        }
        SButton {
            objectName: "bounceDismiss"
            text: "Dismiss"; implicitWidth: 80
            visible: actions.owner.shell.bounceResult.length > 0
            onClicked: actions.owner.shell.dismissBounce()
        }
    }
    Text {
        objectName: "bounceRefusal"
        width: parent.width
        visible: text.length > 0
        wrapMode: Text.Wrap
        text: actions.owner.shell.bounceRefusal
        color: Theme.alarm
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    // A bounce is refused while a clip it renders is silent (ADR-0301):
    // the engine names the files; this opens the list that locates them.
    SButton {
        objectName: "bounceLocateMissing"
        visible: actions.owner.shell.bounceRefusal.length > 0 && typeof missingMedia !== "undefined"
                 && missingMedia.count > 0
        text: "Locate missing audio..."
        implicitHeight: 24
        onClicked: missingMedia.listOpen = true
    }
    Text {
        width: parent.width
        visible: !actions.owner.shell.bounceAvailable
        wrapMode: Text.Wrap
        text: "This engine cannot bounce."
        color: Theme.alarm
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
