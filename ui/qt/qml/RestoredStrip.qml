// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one non-modal line of a restore from autosave (ADR-0303): what is
// shown is the engine's autosave, not the saved file, and the way back.
// Never silent, never a dialog; it goes when the session is saved or opened
// again. Sits in the status line's row, so it adds no height.
import QtQuick
import Sonora

Row {
    id: strip
    required property SessionModel session
    objectName: "restoredStrip"
    visible: session.restoredText.length > 0
    width: visible ? implicitWidth : 0
    spacing: Theme.space2

    Text {
        objectName: "restoredText"
        anchors.verticalCenter: parent.verticalCenter
        text: strip.session.restoredText
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
    }
    SButton {
        objectName: "revertToSaved"
        text: "Revert to saved"
        implicitHeight: 18
        fontPx: Theme.textCaption
        onClicked: strip.session.revertToSaved()
    }
}
