// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase, HP and LP on an Edit header too low for the whole console row
// (ADR-0387): the three switches, lit when in, each saying its value in the
// tooltip. A right-click opens the row itself, with the trim, the knobs and
// the slopes, under them.
import QtQuick
import Sonora

Item {
    id: trio
    required property var filters
    required property int track
    readonly property var info: filters !== null && track >= 0 && track < filters.tracks.length
                                ? filters.tracks[track] : null
    property bool popoverOpen: false
    readonly property bool hovered: flip.hovered || hp.hovered || lp.hovered
    onVisibleChanged: if (!visible) popoverOpen = false
    implicitWidth: 60

    component Switch: SButton {
        id: one
        // The trio: an inline component does not see the file's ids.
        required property var owner
        width: 19; height: owner.height
        fontPx: Theme.textCaption
        tipDelay: 700
        available: owner.info !== null && owner.info.frozen !== true
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onClicked: one.owner.popoverOpen = !one.owner.popoverOpen
        }
    }
    Switch {
        id: flip
        owner: trio
        objectName: "headerPolarity" + trio.track
        width: 18
        text: "ø"
        active: trio.info !== null && trio.info.inverted === true
        activeColour: Theme.caution
        tip: (active ? "Phase inverted" : "Phase normal") + ", trim "
             + (trio.info === null ? "" : trio.info.trimText) + "; right-click for the trim"
        onClicked: trio.filters.togglePolarity(trio.track)
    }
    Switch {
        id: hp
        owner: trio
        objectName: "headerHp" + trio.track
        x: 20
        text: "HP"
        active: trio.info !== null && trio.info.hpOn === true
        tip: "High-pass " + (trio.info === null ? "" : trio.info.hpText) + "; right-click for the knob"
        onClicked: trio.filters.toggle(trio.track, true)
    }
    Switch {
        id: lp
        owner: trio
        objectName: "headerLp" + trio.track
        x: 41
        text: "LP"
        active: trio.info !== null && trio.info.lpOn === true
        tip: "Low-pass " + (trio.info === null ? "" : trio.info.lpText) + "; right-click for the knob"
        onClicked: trio.filters.toggle(trio.track, false)
    }

    Rectangle {
        objectName: "headerConsolePopover" + trio.track
        visible: trio.popoverOpen
        z: 100
        x: trio.width - width
        y: trio.height + 2
        width: 164; height: 42
        radius: Theme.radiusSmall
        color: Theme.raised
        border { width: 1; color: Theme.borderSubtle }
        // Made when asked for: its controls carry the strip's names.
        Loader {
            anchors.centerIn: parent
            active: trio.popoverOpen
            sourceComponent: StripFilters {
                width: 156
                oneRow: true
                filters: trio.filters
                track: trio.track
            }
        }
    }
}
