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
    // The header is narrow: an arrow and the value, the words in the hint.
    property bool compact: false
    readonly property var info: io !== null && row >= 0 && row < io.tracks.length ? io.tracks[row] : null
    // "In 3-4" or "ADAT 1-2" for an unrenamed pair, else the names the I/O Setup gave.
    readonly property string label: {
        if (info === null) return ""
        const first = info.input
        if (first >= 0 && info.channels === 2 && first + 1 < io.inputs.length
            && !io.inputs[first].renamed && !io.inputs[first + 1].renamed)
            return io.inputLabel(first, 2).replace(/ \+ /g, "+")
        return info.inputText.replace(/ \+ /g, "+")
    }
    // What follows the arrow in the header: the number or the names.
    readonly property string value: label.replace(/^In /, "")
    readonly property string hint: "Input: " + value
    signal pickRequested(Item at, int row)

    visible: info !== null && info.audio === true
    available: io !== null && io.known
    alignLeft: true
    bold: false
    fontPx: Theme.textCaption
    elideMode: Text.ElideMiddle
    kindColour: Theme.input
    text: compact ? label : label + "  ▾"
    Accessible.name: hint
    Hint { text: btn.compact ? btn.hint : "" }
    onClicked: pickRequested(btn, row)
}
