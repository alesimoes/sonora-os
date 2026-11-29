// SPDX-License-Identifier: GPL-3.0-or-later
//
// The folder cards and the VCA masters of the Mix window (ADR-0048; out of
// MixWindow.qml), each at its place along the strips: a closed folder is one
// card, a VCA master a strip after the buses. It reads the window (`mix`)
// for the places and owns no state of its own.
import QtQuick
import Sonora

Item {
    id: box
    required property Item mix
    // A strip's width and height, and where the Master's fader zone starts,
    // so a VCA's fader is level with it.
    required property real stripWidth
    required property real stripHeight
    required property real faderTop
    Repeater {
        model: mix.mixer !== null ? mix.mixer.folderCards : []
        FolderCard {
            required property var modelData
            x: mix.column(modelData.slot) * box.stripWidth
            width: box.stripWidth - 2
            height: box.stripHeight
            mixer: mix.mixer
            info: modelData
        }
    }
    Repeater {
        model: mix.vcaList
        VcaStrip {
            required property int index
            required property var modelData
            vcaIndex: index
            faderTop: box.faderTop
            visible: !mix.isHidden("v" + index)
            x: mix.column(mix.slotCount + mix.auxCount + index) * box.stripWidth
            width: box.stripWidth - 2
            height: box.stripHeight
            shell: mix.shell
            session: mix.session
            mixer: mix.mixer
            info: modelData
        }
    }
}
