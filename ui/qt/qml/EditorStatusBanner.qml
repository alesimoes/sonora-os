// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plug-in's own editor, as the engine last said it (ADR-0088): opening,
// open in its window, or why it cannot open or why it closed. The last two
// are held until put away or replaced by the next state, never a status
// line that fades: the operator has to learn why the window is not there.
// A plug-in whose editor cannot open keeps its generic controls below.
import QtQuick
import Sonora

Rectangle {
    id: banner
    // InsertModel.panelEditor: {available, state, banner, text, offerGeneric}.
    property var editor: ({})
    signal dismissed()

    readonly property string kind: editor.banner !== undefined ? editor.banner : "none"
    readonly property bool held: kind === "unsupported" || kind === "closed"

    objectName: "editorStatusBanner"
    visible: kind !== "none"
    height: visible ? bannerRow.implicitHeight + 2 * Theme.space2 : 0
    radius: Theme.radius
    color: held ? Theme.alarmSurface : Theme.raised
    border.color: kind === "closed" ? Theme.alarm : (kind === "unsupported" ? Theme.caution : Theme.borderSubtle)

    Row {
        id: bannerRow
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
        spacing: Theme.space2
        Text {
            objectName: "editorStatusText"
            width: parent.width - (closeButton.visible ? closeButton.width + parent.spacing : 0)
            wrapMode: Text.Wrap
            text: banner.editor.text !== undefined ? banner.editor.text : ""
            color: banner.kind === "closed" ? Theme.alarm : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            id: closeButton
            objectName: "editorStatusDismiss"
            visible: banner.held
            primary: true
            text: "OK"
            implicitHeight: 20
            onClicked: banner.dismissed()
        }
    }
}
