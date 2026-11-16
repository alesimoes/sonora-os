// SPDX-License-Identifier: GPL-3.0-or-later
//
// A track's input, as a button: the Edit window header and the Mix strip both
// wear it. Only audio tracks have one; its text comes from IoSetupModel, so a
// change made in any window reads the same in every other. A click asks the
// host's InputPicker to open under it.
import QtQuick
import Sonora

SButton {
    id: btn
    property IoSetupModel io: null
    property int row: -1
    // The header has no room for the arrow: the text is the whole label.
    property bool compact: false
    readonly property var info: io !== null && row >= 0 && row < io.tracks.length ? io.tracks[row] : null
    // "In 3-4" for an unrenamed pair, else the names the I/O Setup gave.
    readonly property string label: {
        if (info === null) return ""
        const first = info.input
        if (first >= 0 && info.channels === 2 && first + 1 < io.inputs.length
            && !io.inputs[first].renamed && !io.inputs[first + 1].renamed)
            return "In " + (first + 1) + "-" + (first + 2)
        return info.inputText.replace(/ \+ /g, "+")
    }
    signal pickRequested(Item at, int row)

    visible: info !== null && info.audio === true
    available: io !== null && io.known
    alignLeft: true
    bold: false
    fontPx: Theme.textCaption
    text: compact ? label : label + "  ▾"
    onClicked: pickRequested(btn, row)
}
