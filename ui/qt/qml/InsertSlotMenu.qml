// SPDX-License-Identifier: GPL-3.0-or-later
//
// The menu of a filled insert slot, opened by a right-click on it (ADR-0012
// checklist 6). Split out of MixWindow.qml; `host` is the Mix window, whose
// coordinates the menu is placed in and whose inserts it acts on. The two
// Tone Match entries (ADR-0309, the drum window of ADR-0325) only ask the
// shell to open their windows, as signals: this file decides nothing.
import QtQuick
import Sonora

Item {
    id: menu
    required property var host
    objectName: "insertMenu"
    property int track: -1
    property int slot: -1
    readonly property var info: host.inserts !== null && track >= 0 && track < host.inserts.strips.length
                                ? host.inserts.strips[track].slots[slot] : ({ present: false })
    signal toneMatchRequested(int track)
    signal toneMatchDrumRequested(int track)

    function show(t, s, x, y) {
        track = t; slot = s
        if (!info.present) {
            host.inserts.openBrowser(t, s)
            return
        }
        panel.x = Math.min(x, host.width - panel.width - Theme.space2)
        panel.y = Math.min(y, host.height - panel.height - Theme.space2)
        visible = true
    }

    visible: false
    z: 29
    anchors.fill: parent

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: menu.visible = false
    }
    Rectangle {
        id: panel
        z: 1
        width: 172
        height: menuColumn.implicitHeight + 2 * Theme.space1
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong

        Column {
            id: menuColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
            spacing: 2
            Repeater {
                model: [
                    { label: "Parameters", act: "panel", show: true },
                    { label: menu.info.bypass ? "Bypass off" : "Bypass", act: "bypass", show: true },
                    { label: menu.info.active ? "Make inactive" : "Make active", act: "active", show: true },
                    { label: "Retry the chain", act: "retry", show: menu.info.faulted === true },
                    { label: "Replace plugin", act: "replace", show: true },
                    { label: "Tone Match...", act: "tonematch", show: menu.track < menu.host.session.trackCount },
                    { label: "Tone Match Drum...", act: "tonematchdrum",
                      show: menu.track < menu.host.session.trackCount },
                    { label: "Remove", act: "remove", show: true }
                ]
                SButton {
                    required property var modelData
                    visible: modelData.show
                    width: menuColumn.width
                    implicitHeight: 22
                    bold: false
                    fontPx: Theme.textSmall
                    text: modelData.label
                    available: modelData.act !== "retry" || menu.host.shell.implemented("plugin.retry")
                    onClicked: {
                        const t = menu.track, s = menu.slot
                        menu.visible = false
                        switch (modelData.act) {
                        case "panel": menu.host.inserts.openPanel(t, s); break
                        case "bypass": menu.host.inserts.toggleBypass(t, s); break
                        case "active": menu.host.inserts.setActive(t, s, !menu.info.active); break
                        case "retry": menu.host.shell.invoke("plugin.retry", t); break
                        case "replace": menu.host.inserts.openBrowser(t, s); break
                        case "tonematch": menu.toneMatchRequested(t); break
                        case "tonematchdrum": menu.toneMatchDrumRequested(t); break
                        case "remove": menu.host.inserts.remove(t, s); break
                        }
                    }
                }
            }
        }
    }
}
