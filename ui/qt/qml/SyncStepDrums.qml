// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 2 of the Sync Tracks window, walked only with Align drums on (design
// 18.8): the kit the first analysis proposes, ticked, with each track's
// role, and every other audio track unticked so a reverb return can join.
// The first analysis only proposes: it moves no hit. "Confirm and analyse"
// (the window's primary) confirms the ticked list and runs the analysis on
// exactly that list; Review comes after it. Draws what SyncDrumsController
// says.
import QtQuick
import Sonora

Item {
    id: step
    required property var drums
    required property bool running
    objectName: "stStepDrums"
    readonly property int barW: 12

    Text {
        id: intro
        objectName: "stKitHint"
        width: parent.width
        wrapMode: Text.WordWrap
        text: step.drums.kit.length === 0
              ? "The analysis proposed no kit: it found no drum tracks. Go Back and switch Align drums off, or "
                + "check that the drum tracks hold audio."
              : "Tick the tracks that move together as the kit (a reverb return fed only by the drums too), "
                + "untick what does not belong, then Confirm and analyse. The analysis runs again on exactly "
                + "this list; nothing has been moved yet."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    Text {
        id: line
        objectName: "stDrumsLine"
        anchors { top: intro.bottom; topMargin: Theme.space1 }
        width: parent.width
        height: text.length > 0 ? implicitHeight : 0
        elide: Text.ElideRight
        text: step.drums.drumsLine
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Rectangle {
        id: well
        anchors { top: line.bottom; topMargin: Theme.space2; bottom: foot.top; bottomMargin: Theme.space2
                  left: parent.left; right: parent.right }
        radius: Theme.radius
        color: Theme.sunken
        Row {
            id: head
            x: Theme.space2
            y: Theme.space1
            height: 20
            spacing: Theme.space1
            Text {
                width: 24 + Theme.space1 + kitList.nameW
                text: "Kit"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            }
            Text {
                text: "Role"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            }
        }
        ListView {
            id: kitList
            objectName: "stKitList"
            readonly property real nameW: Math.max(120, width * 0.55)
            anchors { top: head.bottom; topMargin: Theme.space1; bottom: parent.bottom; bottomMargin: Theme.space1
                      left: parent.left; right: parent.right; leftMargin: Theme.space2; rightMargin: step.barW + Theme.space1 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: step.drums.kit
            delegate: Row {
                required property var modelData
                required property int index
                objectName: "stKit_" + modelData.id
                height: 26
                spacing: Theme.space1
                SButton {
                    objectName: "stKitTick_" + modelData.id
                    width: 24
                    text: modelData.ticked ? "✓" : ""
                    active: modelData.ticked
                    available: !step.running
                    onClicked: if (available) step.drums.setKitTicked(modelData.id, !modelData.ticked)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: kitList.nameW
                    elide: Text.ElideRight
                    text: modelData.name
                    color: modelData.ticked ? Theme.text : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(80, kitList.width - 24 - kitList.nameW - 2 * Theme.space1)
                    elide: Text.ElideRight
                    text: modelData.role.length > 0 ? modelData.role
                          : (modelData.linked.length > 0 ? "with " + modelData.linked : "not proposed")
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
        }
        // Above the list, so a press on it scrolls and never ticks a row.
        StripScrollBar {
            flick: kitList
            vertical: true
            thumbName: "stKitListBar"
            z: 2
            width: step.barW
            anchors { right: parent.right; rightMargin: Theme.space1; top: kitList.top; bottom: kitList.bottom }
        }
    }

    Text {
        id: foot
        objectName: "stKitState"
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        height: 20
        elide: Text.ElideRight
        text: step.drums.kit.length === 0 ? ""
              : step.drums.analysedOnKit ? "Confirmed, and analysed on this list."
              : step.drums.kitConfirmed ? "Confirmed. Not analysed on this list yet."
              : "Not confirmed."
        color: step.drums.kitConfirmed ? Theme.text : Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
