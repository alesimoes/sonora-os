// SPDX-License-Identifier: GPL-3.0-or-later
//
// One insert slot, A to J, on a channel strip. What it shows, loudest
// first (brain/specs/ui-design.md, "Insert slot"): a fault (alarm, with the
// engine's reason on hover and in the panel), bypass (filled in `bypass`),
// inactive (name in italics on the strip's own surface), running (raised),
// empty (a sunken well with the slot's letter).
//
// Click an empty slot to choose a plugin; click a plugin to open its
// parameters; Ctrl-click bypasses, Ctrl+Start-click makes it inactive;
// right-click for the slot's menu. Drag to another slot or strip to move
// it there, Alt-drag to copy it (InsertModel, insert_controller.h).
import QtQuick
import QtQuick.Controls
import Sonora

Rectangle {
    id: s
    property InsertModel inserts: null
    property Item dragHost: null
    property int track: 0
    property int slot: 0
    property var info: ({ present: false, letter: "?" })
    readonly property bool present: info.present === true
    // ADR-0058: a plugin with a side-chain input gets a key button.
    readonly property bool keyCapable: present && info.keyCapable === true
    readonly property bool keyMissing: keyCapable && info.keyMissing === true
    readonly property string keyName: keyCapable && info.keyName !== undefined ? info.keyName : ""
    property bool keyOpen: false
    function openKey() { if (keyCapable) keyOpen = true }
    readonly property bool dropTarget: dragHost !== null && dragHost.dragging
                                       && dragHost.targetTrack === track && dragHost.targetSlot === slot

    // The slot.* keys' cursor (InsertShortcuts): the next key acts here.
    readonly property var keyCursor: typeof insertShortcuts !== "undefined" ? insertShortcuts : null
    readonly property bool cursorHere: keyCursor !== null && keyCursor.cursorTrack === track
                                       && keyCursor.cursorSlot === slot

    // AS Channel's section dots and gain-reduction bar.
    readonly property var unit: {
        if (!present || inserts === null) return null
        const units = inserts.stripUnits[track]
        if (units === undefined) return null
        for (let i = 0; i < units.length; ++i)
            if (units[i].slot === slot && units[i].kind === "channel") return units[i]
        return null
    }

    // What an empty slot shows under the pointer.
    readonly property string emptyHint: width >= 76 ? "+ Insert " + info.letter : "+ " + info.letter

    objectName: "insert_" + track + "_" + slot
    height: Theme.insertSlotHeight
    radius: Theme.radiusSmall
    color: !present ? (area.containsMouse ? Theme.panel : Theme.sunken)
           : info.faulted ? Theme.alarmSurface
           : !info.active ? Theme.panel
           : (area.containsMouse ? Theme.hover : Theme.raised)
    border.width: 1
    border.color: dropTarget ? Theme.accent
                  : present && info.faulted ? Theme.alarm
                  : !present && area.containsMouse ? Theme.accent
                  : Theme.borderSubtle

    // The cursor is an outline, two rings thick, so it reads without colour:
    // the accent outside, the text colour inside.
    Rectangle {
        objectName: "insertCursor_" + s.track + "_" + s.slot
        visible: s.cursorHere
        anchors.fill: parent
        z: 5
        radius: s.radius
        color: "transparent"
        border { width: 2; color: Theme.accent }
        Rectangle {
            anchors { fill: parent; margins: 2 }
            radius: Math.max(0, s.radius - 2)
            color: "transparent"
            border { width: 1; color: Theme.text }
        }
    }

    // The light edge of a raised control, on a plugin that runs.
    Rectangle {
        visible: s.present && s.info.active && !s.info.bypass && !s.info.faulted
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 1 }
        height: 1
        color: Theme.highlight
    }

    // State at a glance: a green dot runs; bypassed (B, amber) and inactive (a
    // dash, grey) show a letter instead, so colour is not the only cue.
    Rectangle {
        id: stateDot
        objectName: "insertDot_" + s.track + "_" + s.slot
        visible: s.present && !s.info.faulted && s.info.active && !s.info.bypass
        anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
        width: 6; height: 6; radius: 3
        color: !s.info.active ? Theme.textTertiary : s.info.bypass ? Theme.caution : Theme.input
    }

    // ADR-0367: this insert makes the mono track stereo.
    Text {
        id: widenBadge
        objectName: "insertWidens_" + s.track + "_" + s.slot
        visible: s.present && s.info.widens === true
        anchors { right: parent.right; rightMargin: Theme.space1 + (s.keyCapable ? 18 : 0)
                  verticalCenter: parent.verticalCenter }
        text: "M>S"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
        HoverHandler { id: widenHover }
        ToolTip.visible: widenHover.hovered
        ToolTip.text: "this plugin makes this mono track stereo"
    }

    // The state in a letter as well as a colour: B bypassed, a dash inactive.
    Text {
        objectName: "insertState_" + s.track + "_" + s.slot
        visible: s.present && !s.info.faulted && (!s.info.active || s.info.bypass)
        anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
        width: 8
        horizontalAlignment: Text.AlignHCenter
        text: !s.info.active ? "-" : "B"
        color: !s.info.active ? Theme.textTertiary : Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
    }

    Text {
        objectName: "insertName_" + s.track + "_" + s.slot
        anchors { fill: parent; leftMargin: s.present && !s.info.faulted ? Theme.space1 + 10 : Theme.space1
                  rightMargin: Theme.space1 + (s.keyCapable ? keyButton.width + 2 : 0)
                               + (marks.item !== null ? marks.item.dotsWidth + 2 : 0) }
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: s.present ? Text.AlignLeft : Text.AlignHCenter
        elide: Text.ElideRight
        // An empty slot is a blank well; under the pointer it says what a
        // click does ("+ Insert A", or "+ A" on a narrow strip).
        text: !s.present ? (area.containsMouse ? s.emptyHint : "")
              : (s.info.faulted ? "! " : "")
                + (s.inserts !== null ? s.inserts.stripName(s.info.name) : s.info.name)
        color: !s.present ? Theme.accent
               : s.info.faulted ? Theme.alarm
               : !s.info.active ? Theme.textSecondary
               : s.info.bypass ? Theme.textSecondary
               : Theme.text
        font {
            family: Theme.fontFamily
            pixelSize: Theme.textSmall
            italic: s.present && !s.info.active
            weight: s.present && s.info.active ? Font.DemiBold : Font.Normal
        }
    }

    Loader {
        id: marks
        active: s.unit !== null
        anchors { fill: parent; leftMargin: Theme.space1 + 10
                  rightMargin: Theme.space1 + (s.keyCapable ? keyButton.width + 2 : 0) }
        sourceComponent: InsertSlotMarks {
            unit: s.unit
            dotted: s.width >= 76
        }
    }
    Rectangle {
        objectName: "slotGr_" + s.track + "_" + s.slot
        visible: s.unit !== null && s.unit.grValid && !s.info.bypass && s.info.active
        x: Theme.space1; y: s.height - 3
        height: 2
        width: visible ? (s.width - 2 * Theme.space1) * Math.max(0, Math.min(1, s.unit.gr / 20)) : 0
        color: Theme.caution
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: s.present ? Qt.ArrowCursor : Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property point pressAt
        property bool dragged: false
        // The whole name, and what is wrong, under the pointer.
        onContainsMouseChanged: {
            if (s.dragHost === null) return
            if (!containsMouse || !s.present) {
                s.dragHost.hideHint(s.track, s.slot)
                return
            }
            const p = mapToItem(s.dragHost, 0, height)
            s.dragHost.showHint(s.track, s.slot,
                                s.info.name + (!s.info.active ? " (inactive)" : s.info.bypass ? " (bypassed)" : "")
                                + (s.info.faulted ? "\n" + s.info.fault : "")
                                + (s.info.touchesUnmapped > 0 ? "\n" + s.info.touchesNote : "")
                                + (s.keyMissing ? "\nKey: (missing)"
                                   : s.keyName.length > 0 ? "\nKey: " + s.keyName : ""),
                                p.x, p.y, s.info.faulted)
        }
        onPressed: (m) => {
            pressAt = Qt.point(m.x, m.y)
            dragged = false
        }
        onPositionChanged: (m) => {
            if (!pressed || !s.present || s.dragHost === null || (m.buttons & Qt.LeftButton) === 0) return
            if (!dragged && Math.abs(m.x - pressAt.x) + Math.abs(m.y - pressAt.y) < 4) return
            const p = mapToItem(s.dragHost, m.x, m.y)
            if (!dragged) {
                dragged = true
                s.dragHost.beginDrag(s.track, s.slot, s.info.name)
            }
            s.dragHost.dragTo(p.x, p.y, (m.modifiers & Qt.AltModifier) !== 0)
        }
        // `dragged` stays set until the next press, so the click that ends
        // a drag is not also taken as a click on the slot.
        onReleased: (m) => {
            if (dragged) s.dragHost.endDrag((m.modifiers & Qt.AltModifier) !== 0)
        }
        onCanceled: if (dragged && s.dragHost !== null) s.dragHost.cancelDrag()
        onClicked: (m) => {
            if (s.inserts === null || dragged) return
            if (m.button === Qt.RightButton) {
                if (s.dragHost !== null) {
                    const p = mapToItem(s.dragHost, m.x, m.y)
                    s.dragHost.openMenu(s.track, s.slot, p.x, p.y)
                }
                return
            }
            s.inserts.slotClicked(s.track, s.slot, m.modifiers)
        }
    }

    // The side-chain key (ADR-0058): its bus's short name when keyed, "K"
    // when not, "K!" in the caution colour when the bus is gone.
    Rectangle {
        id: keyButton
        objectName: "keyButton_" + s.track + "_" + s.slot
        visible: s.keyCapable
        anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
        width: Math.min(40, keyText.contentWidth + 2 * Theme.space1)
        height: parent.height - 6
        radius: Theme.radiusSmall
        color: keyArea.containsMouse ? Theme.hover : Theme.sunken
        border.width: 1
        border.color: s.keyMissing ? Theme.caution : Theme.borderSubtle
        Text {
            id: keyText
            anchors.centerIn: parent
            text: s.keyMissing ? "K!"
                  : s.keyName.length > 0 ? (s.inserts !== null ? s.inserts.shortName(s.keyName, 5) : s.keyName)
                  : "K"
            color: s.keyMissing ? Theme.caution : s.keyName.length > 0 ? Theme.accent : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
        }
        MouseArea {
            id: keyArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: s.openKey()
        }
    }

    // Opened over the whole Mix window, so the strip's clipping does not cut it.
    Loader {
        active: s.keyOpen && s.dragHost !== null
        parent: s.dragHost
        anchors.fill: parent
        sourceComponent: KeyChooser {
            inserts: s.inserts
            track: s.track
            slot: s.slot
            info: s.info
            anchorX: s.dragHost.mapFromItem(s, 0, s.height).x
            anchorY: s.dragHost.mapFromItem(s, 0, s.height).y + 2
            onClosed: s.keyOpen = false
        }
    }
}
