// SPDX-License-Identifier: GPL-3.0-or-later
//
// The menu of one insert slot of the Mix window, opened by a right-click
// (out of MixWindow.qml): the parameters, bypass, active, retry, replace,
// the assistants that start from a slot, and remove. An empty slot has no
// menu: `show` opens the plug-in chooser on it instead.
import QtQuick
import Sonora

Rectangle {
    required property Item mix
    id: slotMenu
    objectName: "insertMenu"
    property int track: -1
    property int slot: -1
    readonly property var info: mix.inserts !== null && track >= 0 && track < mix.inserts.strips.length
                                ? mix.inserts.strips[track].slots[slot] : ({ present: false })
    function show(t, s, x, y) {
        track = t; slot = s
        if (!info.present) {
            mix.inserts.openBrowser(t, s)
            return
        }
        slotMenu.x = Math.min(x, mix.width - width - Theme.space2)
        slotMenu.y = Math.min(y, mix.height - height - Theme.space2)
        visible = true
    }
    visible: false
    z: 30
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
                { label: slotMenu.info.bypass ? "Bypass off" : "Bypass", act: "bypass", show: true },
                { label: slotMenu.info.active ? "Make inactive" : "Make active", act: "active", show: true },
                { label: "Retry the chain", act: "retry", show: slotMenu.info.faulted === true },
                { label: "Replace plugin", act: "replace", show: true },
                { label: "Tone Match...", act: "tonematch", show: slotMenu.track < mix.session.trackCount },
                { label: "Master Assistant...", act: "master",
                  show: !!mix.inserts && slotMenu.track === mix.inserts.strips.length - 1 },
                { label: "Vocal Glue...", act: "vocalglue", show: slotMenu.track < mix.session.trackCount },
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
                available: modelData.act !== "retry" || mix.shell.implemented("plugin.retry")
                onClicked: {
                    const t = slotMenu.track, s = slotMenu.slot
                    slotMenu.visible = false
                    switch (modelData.act) {
                    case "panel": mix.inserts.openPanel(t, s); break
                    case "bypass": mix.inserts.toggleBypass(t, s); break
                    case "active": mix.inserts.setActive(t, s, !slotMenu.info.active); break
                    case "retry": mix.shell.invoke("plugin.retry", t); break
                    case "replace": mix.inserts.openBrowser(t, s); break
                    case "tonematch": mix.toneMatchRequested(t); break
                    case "master": mix.masterAssistantRequested(); break
                    case "vocalglue": mix.vocalGlueRequested(t); break
                    case "remove": mix.inserts.remove(t, s); break
                    }
                }
            }
        }
    }
}
