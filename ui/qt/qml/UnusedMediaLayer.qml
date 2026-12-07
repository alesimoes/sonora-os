// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0358's dialogs over the window: Remove Unused Audio, Session Trash and
// the Remove Unused Tracks question. One is up at a time and owns the keys.
import QtQuick
import Sonora

Item {
    id: layer
    required property var shell
    required property var session
    property var media: null
    property var trash: null
    readonly property bool anyOpen: (media !== null && media.open) || (trash !== null && trash.open)
                                    || tracks.asking
    objectName: "unusedMediaLayer"
    visible: anyOpen
    // Keys reach a dialog only while the shell's key profile stands aside.
    onAnyOpenChanged: shell.setTextEntry(anyOpen)

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    Loader {
        anchors.fill: parent
        active: layer.media !== null && layer.media.open
        sourceComponent: UnusedMediaDialog { media: layer.media; shell: layer.shell }
    }
    Loader {
        anchors.fill: parent
        active: layer.trash !== null && layer.trash.open
        sourceComponent: SessionTrashDialog { trash: layer.trash; shell: layer.shell }
    }
    RemoveUnusedTracksConfirm {
        id: tracks
        anchors.centerIn: parent
        shell: layer.shell
    }
    Connections {
        target: layer.session
        function onRemoveUnusedTracksRequested(names, argument) {
            if (layer.media) layer.media.close()
            if (layer.trash) layer.trash.close()
            tracks.show(names, argument)
        }
        function onSessionOpened() { tracks.asking = false }
    }
}
