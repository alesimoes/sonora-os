// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master strip's monitor section (ADR-0394): mute and mono on what
// is heard, never on a bounce. Each is lit from the engine's flag, not from
// the press: a refused command leaves it unlit.
import QtQuick
import Sonora

Row {
    id: row
    required property ShellModel shell
    property int buttonHeight: 18
    property int tipDelay: 0
    readonly property bool hovered: mono.hovered || mute.hovered
    readonly property int buttonWidth: Math.max(12, Math.floor((width - spacing) / 2))
    spacing: 2
    SButton {
        id: mono
        objectName: "masterMono"
        text: "MONO"; tip: "Mono: left and right together on both monitors. Not in a bounce"
        tipDelay: row.tipDelay
        implicitWidth: row.buttonWidth; implicitHeight: row.buttonHeight; fontPx: Theme.textCaption
        available: row.shell.engineAlive && row.shell.implemented("monitor.toggle_mono")
        active: row.shell.monitorMono
        onClicked: row.shell.invoke("monitor.toggle_mono", -1)
    }
    SButton {
        id: mute
        objectName: "masterMute"
        text: "M"; tip: "Mute the monitors. Not in a bounce"
        tipDelay: row.tipDelay
        implicitWidth: row.buttonWidth; implicitHeight: row.buttonHeight; fontPx: Theme.textCaption
        available: row.shell.engineAlive && row.shell.implemented("monitor.toggle_mute")
        active: row.shell.monitorMute; activeColour: Theme.mute
        onClicked: row.shell.invoke("monitor.toggle_mute", -1)
    }
}
