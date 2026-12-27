// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console strip's top (ADR-0371, ADR-0387, docs/design/track-filters.md),
// between the input and the inserts, in the order the signal takes: input
// trim, phase, high-pass, low-pass. Per filter a lit In button, a
// frequency knob with its value in Hz under it, and a 12/24 slope toggle.
// Narrow (a narrow Mix strip, the Edit window's header): the two In buttons
// alone; a right-click on either opens the full row over the strip. `oneRow`
// puts the trim and phase beside the filters (the Edit window's header). Both
// start out; an out filter plays bit for bit as none. Audio tracks only.
import QtQuick
import Sonora

Item {
    id: row
    // TrackFilterModel, or null where the window was built without one.
    property var filters: null
    property int track: -1
    property bool narrow: false
    property bool oneRow: false
    readonly property var info: filters !== null && track >= 0 && track < filters.tracks.length
                                ? filters.tracks[track] : null
    readonly property bool shown: info !== null && info.audio === true
    property bool popoverOpen: false

    // One height in both forms and on every track strip, a MIDI track's
    // included (its row is empty), so the faders start level.
    readonly property int rowHeight: 36
    readonly property int stageHeight: oneRow ? 0 : 16
    implicitHeight: filters !== null ? stageHeight + rowHeight : 0

    StripInputStage {
        visible: row.shown && !row.oneRow
        width: row.width
        filters: row.filters
        info: row.info
        track: row.track
    }

    // One filter's controls: In, knob and value, slope.
    component Unit: Item {
        id: unit
        required property bool high
        // The row: an inline component does not see the file's ids.
        required property var owner
        readonly property bool on: unit.owner.info !== null
                                   && (high ? unit.owner.info.hpOn : unit.owner.info.lpOn) === true
        readonly property bool steep: unit.owner.info !== null
                                      && (high ? unit.owner.info.hpSteep : unit.owner.info.lpSteep) === true
        readonly property real hz: unit.owner.info === null ? 0 : (high ? unit.owner.info.hpHz : unit.owner.info.lpHz)
        width: 48
        height: unit.owner.rowHeight
        SButton {
            objectName: (unit.high ? "stripHpfIn" : "stripLpfIn") + unit.owner.track
            x: 0; y: 0
            width: 26; height: 16
            fontPx: Theme.textCaption
            text: unit.high ? "HPF" : "LPF"
            active: unit.on
            tip: (unit.high ? "High-pass" : "Low-pass") + (unit.on ? " in" : " out") + ", click to switch"
            onClicked: unit.owner.filters.toggle(unit.owner.track, unit.high)
        }
        SButton {
            objectName: (unit.high ? "stripHpfSlope" : "stripLpfSlope") + unit.owner.track
            x: 28; y: 0
            width: 20; height: 16
            fontPx: Theme.textCaption
            bold: false
            text: unit.steep ? "24" : "12"
            tip: "Slope, dB per octave"
            onClicked: unit.owner.filters.setSteep(unit.owner.track, unit.high, !unit.steep)
        }
        StripFilterKnob {
            objectName: (unit.high ? "stripHpfKnob" : "stripLpfKnob") + unit.owner.track
            x: 0; y: 18
            implicitWidth: 18; implicitHeight: 18
            filters: unit.owner.filters
            track: unit.owner.track
            high: unit.high
            hz: unit.hz
            lit: unit.on
        }
        Text {
            x: 21; y: 20
            width: 26
            text: unit.owner.filters === null ? "" : unit.owner.filters.hzText(unit.hz)
            color: unit.on ? Theme.textSecondary : Theme.textTertiary
            elide: Text.ElideRight
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
        }
    }

    Row {
        visible: row.shown && !row.narrow
        y: row.stageHeight
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 4
        Loader {
            active: row.oneRow
            visible: active
            sourceComponent: StripInputStage {
                stacked: true
                filters: row.filters
                info: row.info
                track: row.track
            }
        }
        Unit { high: true; owner: row }
        Unit { high: false; owner: row }
    }

    // Narrow: the two switches and their frequencies, a right-click for the
    // knobs and slopes.
    Row {
        id: narrowRow
        visible: row.shown && row.narrow
        y: row.stageHeight
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 2
        Repeater {
            model: [true, false]
            SButton {
                required property bool modelData
                readonly property bool on: row.info !== null
                                           && (modelData ? row.info.hpOn : row.info.lpOn) === true
                objectName: (modelData ? "stripHpfNarrow" : "stripLpfNarrow") + row.track
                width: Math.max(18, Math.floor((row.width - 2) / 2))
                height: 18
                fontPx: Theme.textCaption
                text: modelData ? "HP" : "LP"
                active: on
                tip: (modelData ? "High-pass " : "Low-pass ")
                     + (row.info === null ? "" : row.filters.hzText(modelData ? row.info.hpHz : row.info.lpHz))
                     + "; right-click for the knob and slope"
                onClicked: row.filters.toggle(row.track, modelData)
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: row.popoverOpen = !row.popoverOpen
                }
                Text {
                    anchors { top: parent.bottom; topMargin: 1; horizontalCenter: parent.horizontalCenter }
                    text: row.info === null ? ""
                          : row.filters.hzText(parent.modelData ? row.info.hpHz : row.info.lpHz)
                    color: parent.on ? Theme.textSecondary : Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption - 1; features: { "tnum": 1 } }
                }
            }
        }
    }

    Rectangle {
        objectName: "stripFiltersPopover" + row.track
        visible: row.narrow && row.popoverOpen && row.shown
        z: 100
        y: row.height + 2
        anchors.horizontalCenter: parent.horizontalCenter
        width: 108
        height: row.rowHeight + 6
        radius: Theme.radiusSmall
        color: Theme.raised
        border { width: 1; color: Theme.borderSubtle }
        Row {
            anchors.centerIn: parent
            spacing: 4
            Unit { high: true; owner: row }
            Unit { high: false; owner: row }
        }
    }
}
