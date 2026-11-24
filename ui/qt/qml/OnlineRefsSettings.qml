// SPDX-License-Identifier: GPL-3.0-or-later
//
// Preferences > Assistant > Online references (ADR-0350): the switch (off by
// default), the first-use notice (terms of the site, copyright, lossy audio),
// "keep the audio" (off) and the downloader's path. Every sentence comes from
// OnlineRefModel; the notice text lives in one C++ file for legal review.
import QtQuick
import Sonora

Column {
    id: page
    required property QtObject online
    required property ShellModel shell
    objectName: "onlineRefsSettings"
    spacing: Theme.space2

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }
    component Caption: Text {
        width: page.width
        wrapMode: Text.Wrap
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    component Switch: Rectangle {
        property bool on
        signal toggled()
        width: 40; height: 22; radius: 11
        color: on ? Theme.accent : Theme.raised
        border.color: Theme.borderStrong
        Rectangle {
            width: 16; height: 16; radius: 8; y: 3
            x: parent.on ? parent.width - width - 3 : 3
            color: parent.on ? Theme.textOnAccent : Theme.text
        }
        MouseArea { anchors.fill: parent; onClicked: parent.toggled() }
    }

    onVisibleChanged: if (!visible) online.declineAck()

    Item {
        width: parent.width; height: 22
        Overline { anchors.verticalCenter: parent.verticalCenter; text: "ALLOW ONLINE REFERENCES" }
        Switch {
            objectName: "onlineRefsSwitch"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            on: page.online.enabled
            onToggled: page.online.enabled = !page.online.enabled
        }
    }
    Caption {
        text: "Lets From reference... take the audio of one video link, with the downloader you installed. Off until you allow it."
    }
    Caption {
        objectName: "onlineRefsAckLine"
        visible: text.length > 0
        text: page.online.ackLine
        color: Theme.textTertiary
    }

    // The first-use notice: asked before anything is enabled.
    Rectangle {
        objectName: "onlineRefsNotice"
        visible: page.online.askingAck
        width: parent.width
        height: noticeColumn.height + 2 * Theme.space2
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.caution
        Column {
            id: noticeColumn
            x: Theme.space2; y: Theme.space2
            width: parent.width - 2 * Theme.space2
            spacing: Theme.space2
            Text {
                text: page.online.noticeTitle
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
            }
            Repeater {
                model: page.online.noticePoints
                Caption {
                    required property string modelData
                    required property int index
                    width: noticeColumn.width
                    text: (index + 1) + ". " + modelData
                }
            }
            Row {
                spacing: Theme.space2
                SButton {
                    objectName: "onlineRefsDecline"
                    text: page.online.declineLabel
                    implicitWidth: 92; implicitHeight: 28
                    onClicked: page.online.declineAck()
                }
                SButton {
                    objectName: "onlineRefsAccept"
                    text: page.online.acceptLabel
                    implicitWidth: 160; implicitHeight: 28
                    onClicked: page.online.confirmAck()
                }
            }
        }
    }

    Item {
        width: parent.width; height: 22
        Overline { anchors.verticalCenter: parent.verticalCenter; text: "KEEP THE DOWNLOADED AUDIO" }
        Switch {
            objectName: "onlineRefsKeepSwitch"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            on: page.online.keepAudio
            onToggled: page.online.keepAudio = !page.online.keepAudio
        }
    }
    Caption { text: "Off: the audio is deleted when the analysis ends." }

    Overline { text: "DOWNLOADER PATH" }
    Rectangle {
        width: 260; height: 24
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: pathInput.activeFocus ? Theme.accent : Theme.borderSubtle
        TextInput {
            id: pathInput
            objectName: "onlineRefsPath"
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            selectionColor: Theme.selectionFill
            selectedTextColor: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            text: page.online.ytdlpPath
            onEditingFinished: page.online.ytdlpPath = text
            onActiveFocusChanged: page.shell.setTextEntry(activeFocus)
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: pathInput.text.length === 0 && !pathInput.activeFocus
                text: "empty: yt-dlp from the PATH"
                color: Theme.textTertiary
                font: pathInput.font
            }
        }
    }
}
