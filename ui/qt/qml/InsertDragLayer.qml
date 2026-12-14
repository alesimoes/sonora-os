// SPDX-License-Identifier: GPL-3.0-or-later
//
// Dragging an insert between slots and strips of the Mix window, and what
// is drawn over the strips for the slots: the hint under the pointer and the
// ghost of the plug-in being dragged (out of MixWindow.qml). InsertSlot and
// KeyChooser call it as their `dragHost`. It finds the slot under the
// pointer in the window's strips, which it is given.
import QtQuick
import Sonora

Item {
    required property Item mix
    // The Master strip, the scrolling strips and the repeaters of their rows.
    required property Item bus
    required property Item strips
    required property Item stripRepeater
    required property Item auxRepeater
    required property Item slotMenu
    id: dragLayer
    objectName: "insertDragLayer"
    // The strips reach the Pitch editor the way they reach the slot menu.
    readonly property var pitchPanel: mix.pitchPanel ?? null
    property bool dragging: false
    property bool copying: false
    property int fromTrack: -1
    property int fromSlot: -1
    property int targetTrack: -1
    property int targetSlot: -1
    property string name
    property real gx: 0
    property real gy: 0

    function beginDrag(track, slot, name) {
        hint.visible = false
        fromTrack = track; fromSlot = slot; dragLayer.name = name
        targetTrack = -1; targetSlot = -1
        dragging = true
    }
    function slotIn(st, x, y) {
        if (st === null || !st.visible) return -1
        const f = dragLayer.mapToItem(st.insertFrame, x, y)
        if (f.x < 0 || f.y < 0 || f.x >= st.insertFrame.width || f.y >= st.insertFrame.height) return -1
        const col = st.insertColumn
        const p = dragLayer.mapToItem(col, x, y)
        if (p.x < 0 || p.y < 0 || p.x >= col.width || p.y >= col.height) return -1
        const c = col.childAt(p.x, p.y)
        return c !== null && c.slot !== undefined ? c.slot : -1
    }
    function slotUnder(x, y) {
        // The Master's slots, outside the scrolling strips (ADR-0244).
        const m = slotIn(bus, x, y)
        if (m >= 0) return { track: bus.insertStrip, slot: m }
        // Strips scrolled out of view, and slots scrolled out of their
        // frame, are not drop targets: the pointer is over something else.
        const v = dragLayer.mapToItem(strips, x, y)
        if (v.x < 0 || v.y < 0 || v.x >= strips.width || v.y >= strips.height)
            return { track: -1, slot: -1 }
        for (let i = 0; i < stripRepeater.count; ++i) {
            const s = slotIn(stripRepeater.itemAt(i), x, y)
            if (s >= 0) return { track: i, slot: s }
        }
        // The returns' rows follow the tracks' in InsertModel::strips.
        for (let a = 0; a < auxRepeater.count; ++a) {
            const st = auxRepeater.itemAt(a)
            const s = slotIn(st, x, y)
            if (s >= 0) return { track: st.strip, slot: s }
        }
        return { track: -1, slot: -1 }
    }
    function dragTo(x, y, alt) {
        gx = x; gy = y; copying = alt
        const t = slotUnder(x, y)
        targetTrack = t.track; targetSlot = t.slot
    }
    function endDrag(alt) {
        const ft = fromTrack, fs = fromSlot, tt = targetTrack, ts = targetSlot
        dragging = false
        fromTrack = fromSlot = targetTrack = targetSlot = -1
        if (tt >= 0 && mix.inserts !== null) mix.inserts.dropInsert(ft, fs, tt, ts, alt)
    }
    function cancelDrag() {
        dragging = false
        fromTrack = fromSlot = targetTrack = targetSlot = -1
    }
    function openMenu(track, slot, x, y) {
        hint.visible = false
        slotMenu.show(track, slot, x, y)
    }
    function showHint(track, slot, text, x, y, alarm) {
        if (dragging) return
        hint.track = track; hint.slot = slot
        hint.text = text; hint.alarm = alarm
        hint.x = Math.max(Theme.space1, Math.min(x, mix.width - hint.width - Theme.space1))
        hint.y = y + 2
        hint.visible = true
    }
    function hideHint(track, slot) {
        if (hint.track === track && hint.slot === slot) hint.visible = false
    }

    Rectangle {
        id: hint
        objectName: "insertHint"
        property int track: -1
        property int slot: -1
        property string text
        property bool alarm: false
        visible: false
        width: Math.min(280, hintText.implicitWidth + 2 * Theme.space2)
        height: hintText.implicitHeight + 2 * Theme.space1
        radius: Theme.radiusSmall
        color: hint.alarm ? Theme.alarmSurface : Theme.panel
        border.color: hint.alarm ? Theme.alarm : Theme.borderStrong
        Text {
            id: hintText
            x: Theme.space2; y: Theme.space1
            width: Math.min(implicitWidth, 280 - 2 * Theme.space2)
            wrapMode: Text.Wrap
            text: hint.text
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Rectangle {
        objectName: "insertDragGhost"
        visible: dragLayer.dragging
        x: dragLayer.gx + Theme.space2
        y: dragLayer.gy + Theme.space1
        width: ghostText.implicitWidth + 2 * Theme.space2
        height: Theme.insertSlotHeight + Theme.space1
        radius: Theme.radiusSmall
        color: Theme.raised
        border.color: Theme.accent
        opacity: 0.92
        Text {
            id: ghostText
            anchors.centerIn: parent
            text: (dragLayer.copying ? "Copy " : "Move ") + dragLayer.name
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
        }
    }
}
