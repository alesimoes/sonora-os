// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0358's dialogs over the window: Remove Unused Audio, Session Trash and
// the Remove Unused Tracks question. One is up at a time and owns the keys.
import QtQuick
import Sonora

Item {
    // Not "layer": inside an Item that name is its own layer group.
    id: overlay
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
        active: overlay.media !== null && overlay.media.open
        sourceComponent: UnusedMediaDialog { media: overlay.media; shell: overlay.shell }
    }
    Loader {
        anchors.fill: parent
        active: overlay.trash !== null && overlay.trash.open
        sourceComponent: SessionTrashDialog { trash: overlay.trash; shell: overlay.shell }
    }
    RemoveUnusedTracksConfirm {
        id: tracks
        anchors.centerIn: parent
        shell: overlay.shell
    }
    Connections {
        target: overlay.session
        function onRemoveUnusedTracksRequested(names, ids, ticked) {
            if (overlay.media) overlay.media.close()
            if (overlay.trash) overlay.trash.close()
            tracks.show(names, ids, ticked)
        }
        function onSessionOpened() { tracks.asking = false }
    }
}
