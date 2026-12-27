// SPDX-License-Identifier: GPL-3.0-or-later
//
// Zoom and listening at the left, Reset, Close and Apply at the right. Close
// stays when the editor is off, so the panel always has a way out.
// A fragment of PitchPanel.qml, spliced in at build time by qt/CMakeLists.txt
// where PitchPanel.qml says //#include "PitchActions.qml".

Item {
    width: body.width
    height: 28

    Row {
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        spacing: Theme.space2
        visible: pitchPanel.available
        SButton { objectName: "pitchZoomOut"; text: "Zoom -"; onClicked: pitchPanel.zoomClicked(-1) }
        SButton { objectName: "pitchZoomIn"; text: "Zoom +"; onClicked: pitchPanel.zoomClicked(1) }
        SButton { objectName: "pitchShowAll"; text: "Fit"; tip: "Show the whole take"; onClicked: pitchPanel.showAllClicked() }
        Item { width: Theme.space3; height: 1 }
        SButton {
            objectName: "pitchListen"
            visible: pitchPanel.canListen
            text: "Listen"
            tip: "Hear the selected notes, or what is shown, as edited. Before Apply"
            implicitWidth: 64
            available: pitchPanel.canEdit
            onClicked: if (available) pitchPanel.listenClicked(false)
        }
        SButton {
            objectName: "pitchListenSung"
            visible: pitchPanel.canListen
            text: "As sung"
            tip: "Hear the same notes from the take"
            implicitWidth: 64
            available: pitchPanel.canEdit
            onClicked: if (available) pitchPanel.listenClicked(true)
        }
        SButton {
            objectName: "pitchPlay"
            text: "Play"
            tip: "Play the session from the selected note, or from what is shown. Hears applied edits"
            implicitWidth: 64
            onClicked: pitchPanel.playClicked()
        }
        SButton { objectName: "pitchStop"; text: "Stop"; implicitWidth: 64; onClicked: pitchPanel.stopClicked() }
        SButton {
            objectName: "pitchUndoEdit"
            text: "Undo edit"
            tip: "Take back the last change to the notes, before Apply"
            available: pitchPanel.canEdit && pitchPanel.canUndoEdit
            onClicked: if (available) pitchPanel.undoEditClicked()
        }
        SButton {
            objectName: "pitchRedoEdit"
            text: "Redo edit"
            tip: "Do again what Undo edit took back"
            available: pitchPanel.canEdit && pitchPanel.canRedoEdit
            onClicked: if (available) pitchPanel.redoEditClicked()
        }
        SButton {
            objectName: "pitchUndo"
            visible: pitchPanel.undoText.length > 0
            text: pitchPanel.undoText
            available: pitchPanel.canUndo
            onClicked: if (pitchPanel.canUndo) pitchPanel.undoClicked()
        }
    }
    Row {
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        spacing: Theme.space2
        SButton {
            objectName: "pitchReset"
            visible: pitchPanel.available
            text: "Reset"
            tip: "Every note back to as sung"
            available: pitchPanel.canEdit
            implicitWidth: 76
            onClicked: pitchPanel.resetClicked()
        }
        SButton {
            text: "Close"
            implicitWidth: 76
            onClicked: pitchPanel.close()
        }
        SButton {
            objectName: "pitchApply"
            visible: pitchPanel.available
            text: "Apply"
            active: pitchPanel.canApply
            available: pitchPanel.canApply
            implicitWidth: 96
            onClicked: pitchPanel.applyClicked()
        }
    }
}
