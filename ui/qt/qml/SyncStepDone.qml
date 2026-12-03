// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 4 of the Sync Tracks window: what Apply changed (the tracks moved,
// the tempo map written) and how to take it back. Close is the window's
// primary. Restore the previous tempo lives here, where the map was just
// written. Draws what SyncTracksController and SyncWizard say.
import QtQuick
import Sonora

Item {
    id: step
    required property var st
    required property var wiz
    objectName: "stStepDone"

    Column {
        width: parent.width
        spacing: Theme.space2
        Text {
            objectName: "stDoneText"
            width: parent.width
            wrapMode: Text.WordWrap
            text: step.wiz.doneText
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Text {
            objectName: "stUndoHint"
            width: parent.width
            wrapMode: Text.WordWrap
            text: "Edit > Undo \"Sync Tracks\" puts every region back in one step. "
                  + "Open Sync Tracks again to analyse the result."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        SButton {
            objectName: "stRestoreTempo"
            visible: step.st.drums.alignDrums
            text: "Restore the previous tempo"
            available: step.st.drums.canRestoreTempo
            onClicked: if (available) step.st.drums.restoreTempo()
        }
    }
}
