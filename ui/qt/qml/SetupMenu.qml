// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Setup menu: the toolbar's Setup button opens it over either window.
// Moved out of Main.qml unchanged (a refactor, no behaviour change). The
// floating windows it opens are the loaders Main.qml owns, handed in as
// properties.
import QtQuick
import Sonora

Item {
    id: menu
    objectName: "setupMenu"
    required property var shell
    property var io: null
    required property var syncLoader
    required property var interfacesLoader
    required property var assistantLoader
    // AS-LOUDNESS (ADR-0354): toggled by its Loader's `active`.
    required property var loudnessMonitorLoader
    property var about: null
    visible: false
    z: 10

    function show(px, py) {
        panel.x = Math.min(px, menu.width - panel.width - Theme.space2)
        panel.y = py + Theme.space1
        visible = true
    }

    MouseArea {
        anchors.fill: parent
        z: 9
        onClicked: menu.visible = false
    }
    Rectangle {
        id: panel
        objectName: "setupMenuPanel"
        z: 10
        width: 220
        height: setupColumn.implicitHeight + 2 * Theme.space1
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            id: setupColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
            spacing: 2
            SButton {
                objectName: "setupLatency"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "Latency…"
                onClicked: {
                    menu.visible = false
                    menu.shell.invoke("window.latency", -1)
                }
            }
            SButton {
                objectName: "setupSync"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "Sync…"
                visible: menu.syncLoader.active
                onClicked: {
                    menu.visible = false
                    menu.syncLoader.item.sync.toggleOpen()
                }
            }
            SButton {
                objectName: "setupInterfaces"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "Interfaces…"
                visible: menu.interfacesLoader.active
                onClicked: {
                    menu.visible = false
                    menu.interfacesLoader.item.ifaces.toggleOpen()
                }
            }
            SButton {
                objectName: "setupMixAssistant"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "Mix Assistant…"
                visible: menu.assistantLoader.active
                onClicked: {
                    menu.visible = false
                    menu.assistantLoader.item.assistant.toggleOpen()
                }
            }
            SButton {
                objectName: "setupLoudnessMonitor"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "AS-LOUDNESS…"
                active: menu.loudnessMonitorLoader.active
                onClicked: {
                    menu.visible = false
                    menu.loudnessMonitorLoader.active = !menu.loudnessMonitorLoader.active
                }
            }
            SButton {
                objectName: "setupMixAgent"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "Mix Agent…"
                visible: typeof mixAgent !== "undefined"
                onClicked: {
                    menu.visible = false
                    mixAgent.toggleOpen()
                }
            }
            SButton {
                objectName: "setupPreferences"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "Preferences…"
                onClicked: {
                    menu.visible = false
                    menu.shell.invoke("window.preferences", -1)
                }
            }
            SButton {
                objectName: "setupWindowConfigs"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "Window Configurations…"
                onClicked: {
                    menu.visible = false
                    menu.shell.invoke("window.configurations", -1)
                }
            }
            SButton {
                objectName: "setupIo"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "I/O Setup…"
                available: menu.io !== null
                onClicked: {
                    menu.visible = false
                    if (menu.io !== null) menu.io.open = true
                    else menu.shell.say("I/O Setup is not wired in this window")
                }
            }
            SButton {
                objectName: "setupAbout"
                width: setupColumn.width
                implicitHeight: 26
                bold: false
                fontPx: Theme.textBody
                text: "About Sonora…"
                onClicked: {
                    menu.visible = false
                    menu.about.open = true
                }
            }
        }
    }
}
