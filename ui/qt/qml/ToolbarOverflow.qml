// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "..." menu of the compact toolbar: what an engineer reaches for rarely
// (fade shapes, zoom, the selection fields, keys profile, render path). The
// items always exist, only the popup is hidden, so they can be read while it
// is closed. Nothing that must never be missed lives here: xruns, overruns,
// record refusal and a dead engine are in the bar itself (ADR-0250).
import QtQuick
import Sonora

Rectangle {
    id: menu
    required property ShellModel shell
    required property SessionModel session
    // Null where no Transport window is wired.
    property TransportModel transport: null
    property bool open: false
    // The "..." button is under the pointer: the menu stays open with it.
    property bool anchorHovered: false
    // True while the bar is too narrow for Zoomer and Scrubber: they live here.
    property bool compact: false
    // True while the selection fields are not in the bar itself.
    property bool showSelection: true

    visible: open
    z: 70
    width: 292
    height: col.height + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.raised
    border.color: Theme.borderStrong
    HoverHandler { id: hover }

    Timer {
        id: closer
        interval: 1
        onTriggered: if (!menu.anchorHovered && !hover.hovered) menu.open = false
    }
    onAnchorHoveredChanged: if (open && !anchorHovered) closer.restart()
    Connections {
        target: hover
        function onHoveredChanged() { if (menu.open && !hover.hovered) closer.restart() }
    }

    component Caption: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    Column {
        id: col
        x: Theme.space3; y: Theme.space3
        width: parent.width - 2 * Theme.space3
        spacing: Theme.space3

        // The shapes the no-dialog fade keys make: a key that makes an unseen
        // shape would be guessing on the operator's behalf. A click picks the
        // next shape.
        Row {
            spacing: Theme.space3
            Repeater {
                model: [["FADE", "fadeShape"], ["X-FADE", "crossfadeShape"]]
                Column {
                    id: shapeField
                    required property var modelData
                    width: 110
                    objectName: modelData[1]
                    Caption { text: shapeField.modelData[0] }
                    Text {
                        text: shapeField.modelData[1] === "fadeShape" ? menu.session.fadeShape
                                                                      : menu.session.crossfadeShape
                        color: shapeArea.containsMouse ? Theme.accent : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; underline: shapeArea.containsMouse }
                        MouseArea {
                            id: shapeArea
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: shapeField.modelData[1] === "fadeShape"
                                       ? menu.session.cycleFadeShape()
                                       : menu.session.cycleCrossfadeShape()
                        }
                    }
                }
            }
        }
        // The Fades dialog (Ctrl+F): every shape and length, not only the
        // two the keys make.
        SButton {
            objectName: "fadesButton"
            text: "Fades…"
            onClicked: menu.shell.invoke("edit.fades", -1)
        }
        Row {
            spacing: 2
            ToolIconButton {
                shell: menu.shell; icon: "zoom-out"; name: "Zoom out"; command: "zoom.out"; iconSize: 16
                width: 24; height: 24
            }
            ToolIconButton {
                shell: menu.shell; icon: "zoom-in"; name: "Zoom in"; command: "zoom.in"; iconSize: 16
                width: 24; height: 24
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: Theme.space2
                text: menu.session.zoomText
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
            // Where the bar is too narrow for them.
            ToolIconButton {
                visible: menu.compact
                shell: menu.shell; icon: "tool-zoomer"; name: "Zoomer"; command: "tool.zoom"
                active: menu.session.tool === "Zoomer"
            }
            ToolIconButton {
                visible: menu.compact
                shell: menu.shell; icon: "tool-scrubber"; name: "Scrubber"; command: "tool.scrub"
                active: menu.session.tool === "Scrubber"
            }
        }
        Row {
            visible: menu.showSelection
            spacing: Theme.space3
            Repeater {
                model: [["START", menu.session.selectionStart], ["END", menu.session.selectionEnd],
                        ["LENGTH", menu.session.selectionLength]]
                Column {
                    required property var modelData
                    Caption { text: modelData[0] }
                    Text {
                        text: modelData[1]
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                    }
                }
            }
        }
        VarispeedField { objectName: "varispeed"; shell: menu.shell }
        Text {
            objectName: "barTempo"
            // The map's tempo where the counter is, not its first entry.
            text: menu.transport !== null
                  ? menu.transport.tempoText + " bpm  " + menu.transport.meterText
                  : menu.session.tempoText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: "Keys: " + menu.shell.profileName + " · " + menu.shell.formatText
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: menu.shell.renderPath + " · meters " + menu.shell.meterHz + " Hz"
            color: menu.shell.softwareRendering ? Theme.alarm : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        // The window title is not ours on the appliance, so the name is here.
        Text {
            objectName: "sessionName"
            width: parent.width
            elide: Text.ElideMiddle
            text: menu.session.sessionName
            color: menu.session.synthetic ? Theme.caution : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
    }
}
