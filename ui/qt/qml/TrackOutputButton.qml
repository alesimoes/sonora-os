// SPDX-License-Identifier: GPL-3.0-or-later
//
// A track's output, as a button: the Edit window header and the Mix strip
// both wear it, beside the input button. It shows where the fader feeds
// (ADR-0024: the Master, whose pair is "Out 1-2", or an aux bus) and a click
// opens the same chooser the Mix strip always had. MIDI tracks have no audio
// output, so they have no button. The label is the same text in both windows.
import QtQuick
import Sonora

SButton {
    id: btn
    property SendModel sends: null
    property IoSetupModel io: null
    property int row: -1
    // The header is narrow: an arrow and the value, the words in the hint.
    property bool compact: false
    readonly property var info: sends !== null && row >= 0 && row < sends.strips.length
                                ? sends.strips[row] : null
    // "Out 1-2" for the Master on its pair, "Out 8" for a device output,
    // "Out 16 (missing)" for one the device lacks, else "Out " and the bus name.
    readonly property string label: {
        if (info === null) return ""
        if (info.output === "Master" && io !== null && io.known)
            return "Out " + (io.masterPair + 1) + "-" + (io.masterPair + 2)
        const l = info.outputLabel
        return l.indexOf("Out ") === 0 ? l : "Out " + l
    }
    // What the chip is coloured by: the Main (Master), an internal bus, or
    // the device's outputs.
    readonly property string kind: info === null ? "" : info.output === "Master" ? "main"
                                   : info.outputLabel.indexOf("Out ") === 0 ? "output" : "bus"
    readonly property bool missing: info !== null && info.outputMissing === true

    readonly property string value: label.replace(/^Out /, "")
    readonly property string hint: "Output: " + (info !== null && info.output === "Master" ? "Master " : "") + value
                                   + (missing ? ". " + info.outputNotice : "")

    visible: info !== null && info.sends === true
    alignLeft: true
    bold: false
    fontPx: Theme.textCaption
    elideMode: Text.ElideMiddle
    kindColour: kind === "main" ? Theme.solo : kind === "bus" ? Theme.automationPan : Theme.accent
    text: compact ? (kind === "bus" ? value : label) : label
    Accessible.name: hint
    Hint { text: btn.compact || btn.missing ? btn.hint : "" }
    onClicked: sends.openOutputChooser(row)
}
