// SPDX-License-Identifier: GPL-3.0-or-later
//
// The menu of one insert slot of the Mix window, opened by a right-click
// (out of MixWindow.qml): the parameters, bypass, active, retry, replace,
// the assistants that start from a slot, and remove. An audio track's menu
// starts with the Pitch Editor, which is not a plug-in and takes no slot. An
// empty slot has a menu only for that; otherwise `show` opens the plug-in
// chooser on it.
import QtQuick
import Sonora

Rectangle {
    required property Item mix
    id: slotMenu
    objectName: "insertMenu"
    property int track: -1
    property int slot: -1
    readonly property var info: mix.inserts !== null && slot >= 0 && track >= 0 && track < mix.inserts.strips.length
                                ? mix.inserts.strips[track].slots[slot] : ({ present: false })
    property bool pitchOffered: false
    property string pitchWhy: ""
    function show(t, s, x, y) {
        track = t; slot = s
        const pitch = mix.pitchPanel
        pitchOffered = pitch !== null && t < mix.session.trackCount && pitch.offeredFor(t)
        pitchWhy = pitchOffered ? pitch.disabledReasonFor(t) : ""
        if (!info.present && !pitchOffered) {
            mix.inserts.openBrowser(t, s)
            return
        }
        visible = true
        // Laid out now: until then the rows lie on top of each other and the
        // height the clamp below reads is the last opening's.
        menuColumn.forceLayout()
        slotMenu.x = Math.min(x, mix.width - width - Theme.space2)
        slotMenu.y = Math.min(y, mix.height - height - Theme.space2)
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
        SButton {
            objectName: "insertMenuPitch"
            visible: slotMenu.pitchOffered
            width: menuColumn.width
            implicitHeight: 22
            bold: false
            fontPx: Theme.textSmall
            text: "Pitch Editor…"
            available: slotMenu.pitchWhy.length === 0
            onClicked: {
                if (!available) return
                slotMenu.visible = false
                slotMenu.mix.shell.invoke("pitch.edit", -1)
            }
        }
        Text {
            objectName: "insertMenuPitchWhy"
            visible: slotMenu.pitchOffered && slotMenu.pitchWhy.length > 0
            width: menuColumn.width
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: slotMenu.pitchWhy
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        Rectangle {
            visible: slotMenu.pitchOffered
            width: menuColumn.width
            height: 1
            color: Theme.borderSubtle
        }
        Repeater {
            model: [
                { label: "Parameters", act: "panel", show: slotMenu.info.present },
                { label: slotMenu.info.bypass ? "Bypass off" : "Bypass", act: "bypass", show: slotMenu.info.present },
                { label: slotMenu.info.active ? "Make inactive" : "Make active", act: "active", show: slotMenu.info.present },
                { label: "Retry the chain", act: "retry", show: slotMenu.info.faulted === true },
                { label: slotMenu.info.present ? "Replace plugin" : "Insert plugin…", act: "replace", show: true },
                { label: "Tone Match...", act: "tonematch",
                  show: slotMenu.info.present && slotMenu.track < mix.session.trackCount },
                { label: "Master Assistant...", act: "master",
                  show: slotMenu.info.present && !!mix.inserts && slotMenu.track === mix.inserts.strips.length - 1 },
                { label: "Vocal Glue...", act: "vocalglue",
                  show: slotMenu.info.present && slotMenu.track < mix.session.trackCount },
                { label: "Guitar Rebuild...", act: "guitarrebuild",
                  show: !!mix.inserts && slotMenu.track < mix.inserts.strips.length - 1 },
                { label: "Guitar Layer...", act: "guitarlayer",
                  show: !!mix.inserts && slotMenu.track < mix.inserts.strips.length - 1 },
                { label: "Drum Kit Maker...", act: "drumkits",
                  show: slotMenu.info.present && !!mix.drumKits
                        && mix.drumKits.isTrigger(slotMenu.track, slotMenu.slot) },
                { label: "Note Map...", act: "rootmap",
                  show: slotMenu.info.present && !!mix.rootMap
                        && mix.rootMap.panelState(slotMenu.track, slotMenu.slot).shown === true },
                { label: "Remove", act: "remove", show: slotMenu.info.present }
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
                    case "guitarrebuild": mix.guitarRebuildRequested(t); break
                    case "guitarlayer": mix.guitarLayerRequested(t); break
                    case "rootmap": mix.rootMapRequested(t, s); break
                    case "drumkits": mix.drumKits.openMaker(t, s); break
                    case "remove": mix.inserts.remove(t, s); break
                    }
                }
            }
        }
    }
}
