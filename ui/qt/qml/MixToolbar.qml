// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's own row of buttons, at its top right (out of
// MixWindow.qml): the groups (ADR-0041), the views of a strip (MixModel),
// the sends' bank and "+ Bus" (ADR-0022), and the session's delay
// compensation. It reads the window (`mix`) and owns no state of its own.
import QtQuick
import Sonora

Item {
    id: bar
    required property Item mix
    // The Strips menu the "Strips" button opens, and the button for it.
    required property Item stripsPopup
    readonly property alias stripsButton: stripsButton
    // Where the row starts, so the window's note ends before it.
    readonly property real leftEdge: groupControls.x
    readonly property real rowBottom: viewControls.y + viewControls.height

    // Groups (ADR-0041): Group makes one of the selected tracks; the others
    // act on the group of the selected track and say so when it is in none.
    Row {
        id: groupControls
        objectName: "groupControls"
        anchors { right: viewControls.left; rightMargin: Theme.space3; top: parent.top; topMargin: Theme.space1 }
        spacing: 2
        visible: mix.mixer !== null
        width: visible ? implicitWidth : 0
        readonly property int sel: mix.session.selectedTrack
        readonly property int group: mix.mixer !== null && sel >= 0 && sel < mix.mixer.trackGroups.length
                                     ? mix.mixer.trackGroups[sel] : -1
        SButton {
            objectName: "mixBalanceOpen"
            text: "Mix Balance..."; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.mixBalanceRequested()
        }
        SButton {
            objectName: "mixGroupsToggle"
            text: "Groups"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.session.groupsListOpen
            onClicked: mix.session.groupsListOpen = !mix.session.groupsListOpen
        }
        SButton {
            objectName: "groupNew"
            text: "Group"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.shell.invoke("group.new", -1)
        }
        SButton {
            objectName: "groupSuspend"
            text: "Suspend"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: groupControls.group >= 0 && mix.mixer.groupSuspended[groupControls.group] === true
            onClicked: mix.shell.invoke("group.toggle_suspend", groupControls.sel)
        }
        SButton {
            objectName: "groupMode"
            text: groupControls.group >= 0 && mix.mixer.groupSummaries[groupControls.group].indexOf("Absolute") >= 0
                  ? "Absolute" : "Relative"
            implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.mixer.setGroupRelative(groupControls.sel, text === "Absolute")
        }
        SButton {
            objectName: "groupDissolve"
            text: "Ungroup"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.shell.invoke("group.dissolve", groupControls.sel)
        }
    }
    // The views: which sections of a strip are drawn (MixModel, ui-design.md
    // "Mixer strip anatomy"). A collapsed section gives its height to the fader.
    Row {
        id: viewControls
        objectName: "viewControls"
        anchors { right: sendControls.left; rightMargin: Theme.space3; top: parent.top; topMargin: Theme.space1 }
        spacing: 2
        visible: mix.mixer !== null
        width: visible ? implicitWidth : 0
        SButton {
            objectName: "meterPoint"
            text: mix.mixer !== null && mix.mixer.meterPoint === "pre" ? "Pre" : "Post"
            implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.meterPoint === "pre"
            onClicked: mix.mixer.meterPoint = mix.mixer.meterPoint === "pre" ? "post" : "pre"
        }
        SButton {
            objectName: "viewIO"
            text: "I/O"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.showIO
            onClicked: mix.mixer.showIO = !mix.mixer.showIO
        }
        SButton {
            objectName: "viewInsertsAE"
            text: "Ins A-E"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.showInsertsAE
            onClicked: mix.mixer.showInsertsAE = !mix.mixer.showInsertsAE
        }
        SButton {
            objectName: "viewInsertsFJ"
            text: "Ins F-J"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.showInsertsFJ
            onClicked: mix.mixer.showInsertsFJ = !mix.mixer.showInsertsFJ
        }
        SButton {
            id: stripsButton
            objectName: "stripsButton"
            text: "Strips"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            implicitWidth: 50 + (mix.hiddenCount > 0 ? 18 : 0)
            labelOffset: mix.hiddenCount > 0 ? -9 : 0
            active: stripsPopup.visible
            onClicked: stripsPopup.toggle()
            Rectangle {
                objectName: "hiddenBadge"
                visible: mix.hiddenCount > 0
                anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                width: 14; height: 14; radius: 7
                color: Theme.caution
                Text {
                    anchors.centerIn: parent
                    text: mix.hiddenCount
                    color: Theme.window
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption - 1; weight: Font.DemiBold }
                }
            }
        }
        Item { width: Theme.space2; height: 1 }
        // Of the selected tracks (ADR-0048); a refusal is held.
        SButton {
            objectName: "newVca"
            text: "+ VCA"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.mixer.newVca("")
        }
        SButton {
            objectName: "newFolder"
            text: "Folder"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.mixer.newFolder("")
        }
        SButton {
            objectName: "viewLoudness"
            visible: mix.loudness !== null
            text: "Loudness"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.loudness !== null && mix.loudness.panelOpen
            onClicked: mix.loudness.togglePanel()
        }
    }
    Row {
        id: sendControls
        objectName: "sendControls"
        // Not anchored to `compensation`: its width would be bound to its
        // own visibility (a binding loop); the margin is its room.
        anchors { right: parent.right; top: parent.top; topMargin: Theme.space1
                  rightMargin: Theme.space4 + (compensation.visible ? compensation.implicitWidth + Theme.space3 : 0) }
        spacing: 2
        visible: mix.sends !== null
        width: visible ? implicitWidth : 0
        // The sends' own switch: A-E or F-J, and a click on the one in use
        // collapses the sends.
        SButton {
            objectName: "sendBankAE"
            text: "Sends A-E"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.sends !== null && mix.sends.bank === 0 && (mix.mixer === null || mix.mixer.showSends)
            onClicked: mix.pickSends(0)
        }
        SButton {
            objectName: "sendBankFJ"
            text: "Sends F-J"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.sends !== null && mix.sends.bank === 5 && (mix.mixer === null || mix.mixer.showSends)
            onClicked: mix.pickSends(5)
        }
        Item { width: Theme.space2; height: 1 }
        SButton {
            objectName: "newBus"
            text: "+ Bus"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.sends.newBus()
        }
    }
    Text {
        id: compensation
        objectName: "compensation"
        anchors { right: parent.right; top: parent.top; margins: Theme.space3; rightMargin: Theme.space4 }
        visible: mix.inserts !== null
        text: mix.inserts !== null ? mix.inserts.compensationText : ""
        color: mix.inserts !== null && mix.inserts.compensationShort ? Theme.alarm : Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 }
               weight: mix.inserts !== null && mix.inserts.compensationShort ? Font.DemiBold : Font.Normal }
    }
}
