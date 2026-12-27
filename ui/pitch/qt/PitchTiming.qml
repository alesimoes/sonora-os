// SPDX-License-Identifier: GPL-3.0-or-later
//
// Notes in time (ADR-0398): what to align to, how much, and the proposals.
// Align only shows where the notes would go; Move does it.
// A fragment of PitchPanel.qml, spliced in at build time by qt/CMakeLists.txt
// where PitchPanel.qml says //#include "PitchTiming.qml"; it uses the ids
// pitchPanel and body from there, so it is not a standalone component.

Row {
    objectName: "pitchTimingRow"
    // Removed, not greyed, where the engine cannot move notes.
    visible: pitchPanel.available && pitchPanel.canTime
    spacing: Theme.space2
    height: 28

    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "ALIGN TO"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold; letterSpacing: 1 }
    }
    ChoiceDropDown {
        objectName: "pitchAlignTo"
        key: "pitch_align"
        width: 170
        anchors.verticalCenter: parent.verticalCenter
        popupParent: pitchPanel
        labels: pitchPanel.alignNames
        current: pitchPanel.alignIndex
        altResets: false
        onPicked: (index) => pitchPanel.alignChosen(index)
    }
    SButton {
        objectName: "pitchAlign"
        anchors.verticalCenter: parent.verticalCenter
        text: "Align"
        tip: "Show where the notes would go. Nothing moves yet"
        implicitWidth: 64
        available: pitchPanel.canEdit
        onClicked: if (available) pitchPanel.alignClicked()
    }
    Text {
        width: 96
        horizontalAlignment: Text.AlignRight
        anchors.verticalCenter: parent.verticalCenter
        text: "AMOUNT  " + Math.round(pitchPanel.timingAmount) + "%"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold; letterSpacing: 1 }
    }
    Item {
        objectName: "pitchTimingAmount"
        width: 120
        height: 24
        anchors.verticalCenter: parent.verticalCenter
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 4
            radius: 2
            color: Theme.sunken
            border.color: Theme.borderSubtle
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: pitchPanel.timingAmount / 100 * parent.width
            height: 4
            radius: 2
            color: Theme.accent
        }
        MouseArea {
            anchors.fill: parent
            enabled: pitchPanel.canEdit
            function set(x) { pitchPanel.timingAmountMoved(Math.round(100 * Math.max(0, Math.min(1, x / width)))) }
            onPressed: (mouse) => set(mouse.x)
            onPositionChanged: (mouse) => set(mouse.x)
        }
    }
    SButton {
        objectName: "pitchAcceptTiming"
        anchors.verticalCenter: parent.verticalCenter
        visible: pitchPanel.proposalCount > 0
        text: "Move " + pitchPanel.acceptedCount + (pitchPanel.acceptedCount === 1 ? " note" : " notes")
        active: true
        implicitWidth: 112
        onClicked: pitchPanel.acceptTimingClicked()
    }
    SButton {
        objectName: "pitchDropProposals"
        anchors.verticalCenter: parent.verticalCenter
        visible: pitchPanel.proposalCount > 0
        text: "Cancel"
        implicitWidth: 64
        onClicked: pitchPanel.dropProposalsClicked()
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: pitchPanel.proposalCount > 0 ? "Click a tag to leave that note where it is."
              : "Works on the selected notes, or on all of them."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
