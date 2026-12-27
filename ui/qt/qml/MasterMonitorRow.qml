// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master strip's monitor section (ADR-0394): mute, dim and mono on what
// is heard, never on a bounce. Each is lit from the engine's flag, not from
// the press: a refused command leaves it unlit.
import QtQuick
import Sonora

Row {
    id: row
    required property ShellModel shell
    property int buttonHeight: 18
    property int tipDelay: 0
    readonly property bool hovered: dim.hovered || mono.hovered || mute.hovered
    readonly property int buttonWidth: Math.max(12, Math.floor((width - 2 * spacing) / 3))
    spacing: 2
    SButton {
        id: dim
        objectName: "masterDim"
        text: "DIM"; tip: "Dim: the monitors 20 dB down. Not in a bounce"
        tipDelay: row.tipDelay
        implicitWidth: row.buttonWidth; implicitHeight: row.buttonHeight; fontPx: Theme.textCaption
        available: row.shell.engineAlive && row.shell.implemented("monitor.toggle_dim")
        active: row.shell.monitorDim
        onClicked: row.shell.invoke("monitor.toggle_dim", -1)
    }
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
