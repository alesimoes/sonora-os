// SPDX-License-Identifier: GPL-3.0-or-later
//
// The middle of a channel strip, between the controls above and the fader:
// the inserts A to J and the chain's delay, the sends, and the output
// button (ADR-0022, ADR-0024). Extracted from ChannelStrip.qml so the strip
// keeps to its own concerns; it reads the strip's budgets and views
// (`strip`), it owns none of them.
import QtQuick
import Sonora

Item {
    id: sections
    required property Item strip
    readonly property alias insertFrame: insertFrame
    readonly property alias insertColumn: insertColumn
    readonly property alias outputButton: outputButton
    implicitHeight: outputButton.y + outputButton.height
    // What the captions and the pre-fader marker take, so the strip can
    // take it from the inserts' room and not from the fader.
    readonly property real chrome: unitView.height + insertsHeader.anchors.topMargin + insertsHeader.height + sendsHeader.height + sendsHeader.anchors.topMargin
                                   + outputHeader.height + outputHeader.anchors.topMargin

    // The Master's output pair (IoSetupModel, SetMonitorBus): a click takes
    // the next pair no output path plays on; a refusal is a held notice.
    readonly property var masterPairs: strip.io !== null && strip.isBus ? strip.io.pairs : []
    readonly property string masterPairText: {
        for (let i = 0; i < masterPairs.length; ++i) {
            if (masterPairs[i].pair === strip.io.masterPair && masterPairs[i].width === 2) return masterPairs[i].text
        }
        return strip.io !== null ? "Out " + (strip.io.masterPair + 1) + "-" + (strip.io.masterPair + 2) : "Out 1-2"
    }
    function nextMasterPair() {
        const n = masterPairs.length
        let at = 0
        for (let i = 0; i < n; ++i) if (masterPairs[i].pair === strip.io.masterPair && masterPairs[i].width === 2) at = i
        for (let k = 1; k <= n; ++k) {
            const p = masterPairs[(at + k) % n]
            if (p.width !== 2) continue
            if (!p.taken || p.pair === strip.io.masterPair) { strip.io.setMasterPair(p.pair); return }
        }
    }

    // The strip's first console unit, drawn above the inserts where the Mix
    // view asks and the strip is wide enough (narrow strips keep the slot).
    readonly property var consoleUnit: {
        if (strip.inserts === null || strip.insertStrip < 0 || strip.mixer === null || !strip.mixer.showChannelView
            || strip.width < Theme.stripRegular - 2) return null
        const units = strip.inserts.stripUnits[strip.insertStrip]
        return units !== undefined && units.length > 0 ? units[0] : null
    }

    // AS Channel or AS Console EQ, compact; no height where there is none.
    Loader {
        id: unitView
        anchors { left: parent.left; right: parent.right; top: parent.top
                  leftMargin: Theme.space1; rightMargin: Theme.space1 }
        active: sections.consoleUnit !== null
        height: active ? 98 : 0
        sourceComponent: StripChannelView {
            objectName: "stripUnit" + sections.strip.insertStrip
            inserts: sections.strip.inserts
            stripIndex: sections.strip.insertStrip
            unit: sections.consoleUnit
        }
    }

    SectionHeader {
        id: insertsHeader
        objectName: strip.isBus ? "masterInsertsHeader" : "insertsHeader" + strip.track
        anchors { left: parent.left; right: parent.right; top: unitView.bottom
                  topMargin: unitView.active ? Theme.space1 : 0 }
        label: "Inserts"
        // Inserts sit before the fader: the marker the review asked for.
        note: pitchMarker.visible ? "" : "pre-fader"
        shown: insertArea.visible
    }
    PitchMarker {
        id: pitchMarker
        readonly property var pitch: strip.dragHost !== null ? strip.dragHost.pitchPanel ?? null : null
        objectName: strip.isBus ? "" : "pitchMarker" + strip.track
        visible: !strip.isBus && pitch !== null && insertsHeader.shown
                 && pitch.tunedTracks.indexOf(strip.track) >= 0
        anchors { right: insertsHeader.right; bottom: insertsHeader.bottom }
        height: 12
        z: 2
        onClicked: pitch.reopen(strip.track)
    }

    // --- inserts A to J, and the chain's delay ---
    Item {
        id: insertArea
        objectName: strip.isBus ? "masterInserts" : "inserts" + strip.track
        anchors { left: parent.left; right: parent.right; top: insertsHeader.bottom
                  leftMargin: Theme.space1; rightMargin: Theme.space1 }
        height: strip.insertsHeight
        visible: strip.inserts !== null && (strip.insertCount > 0 || strip.hiddenInserts > 0)

        ScrollFrame {
            id: insertFrame
            contentHeight: insertColumn.height
            objectName: strip.isBus ? "masterInsertFrame" : "insertFrame" + strip.track
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: delay.top }
            Column {
                id: insertColumn
                width: parent.width
                spacing: 1
                Repeater {
                    model: strip.inserts === null || strip.insertStrip < 0 ? 0 : strip.insertCount
                    InsertSlot {
                        required property int index
                        width: insertColumn.width
                        inserts: strip.inserts
                        dragHost: strip.dragHost
                        track: strip.insertStrip
                        slot: strip.firstInsert + index
                        info: strip.insertInfo !== null ? strip.insertInfo.slots[slot]
                                                        : ({ present: false, letter: String.fromCharCode(65 + slot) })
                    }
                }
            }
        }
        Text {
            id: delay
            objectName: strip.isBus ? "masterDelay" : "delay" + strip.track
            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
            height: 12
            width: Math.min(implicitWidth, parent.width)
            elide: Text.ElideRight
            // Frames and milliseconds; the words, with the session's alignment, on hover.
            text: strip.insertInfo !== null ? strip.insertInfo.pdcText : ""
            color: strip.insertInfo !== null && strip.insertInfo.latency > 0 ? Theme.textSecondary : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
            Hint { text: strip.insertInfo !== null ? strip.insertInfo.pdcNote : "" }
        }
        // Touches the strip's plug-in host lost; absent while none were.
        Text {
            objectName: strip.isBus ? "" : "touchesLost" + strip.track
            anchors { left: parent.left; bottom: parent.bottom }
            height: 12
            visible: strip.insertInfo !== null && strip.insertInfo.touchesLost > 0
            text: strip.insertInfo !== null ? strip.insertInfo.touchesLostText : ""
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
            Accessible.description: strip.insertInfo !== null ? strip.insertInfo.touchesLostNote : ""
        }
        // A collapsed bank with a plugin in it says so.
        Text {
            objectName: strip.isBus ? "masterInsertsMore" : "insertsMore" + strip.track
            anchors { right: parent.right; bottom: parent.bottom }
            height: 12
            visible: strip.hiddenInserts > 0
            text: "+" + strip.hiddenInserts
            color: Theme.accent
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold
                   features: { "tnum": 1 } }
        }
    }

    SectionHeader {
        id: sendsHeader
        objectName: strip.isBus ? "" : "sendsHeader" + strip.track
        // Clear of the chain's delay line above it.
        anchors { left: parent.left; right: parent.right; top: insertArea.bottom
                  topMargin: insertArea.visible ? 3 : 0 }
        label: "Sends"
        shown: sendArea.visible
        note: strip.sends !== null && strip.sends.bank === 5 ? "F-J" : "A-E"
    }

    // --- sends: five of A to J ---
    Item {
        id: sendArea
        objectName: strip.isBus ? "" : "sends" + strip.track
        anchors { left: parent.left; right: parent.right; top: sendsHeader.bottom; topMargin: 0
                  leftMargin: Theme.space1; rightMargin: Theme.space1 }
        height: strip.sendsHeight
        visible: strip.sends !== null && strip.viewSends
        readonly property var info: strip.sends !== null && !strip.isBus && strip.track < strip.sends.strips.length
                                    ? strip.sends.strips[strip.track] : null

        ScrollFrame {
            anchors.fill: parent
            objectName: strip.isBus ? "" : "sendFrame" + strip.track
            contentHeight: 5 * Theme.insertSlotHeight + 4
            Column {
                width: parent.width
                spacing: 1
                visible: !strip.isBus && sendArea.info !== null && sendArea.info.sends
                Repeater {
                    model: strip.isBus || strip.sends === null ? 0 : 5
                    SendSlot {
                        required property int index
                        width: sendArea.width
                        sends: strip.sends
                        stripIndex: strip.track
                        slot: strip.sends.bank + index
                        info: sendArea.info !== null ? sendArea.info.slots[strip.sends.bank + index]
                                                     : ({ present: false, letter: String.fromCharCode(65 + strip.sends.bank + index) })
                    }
                }
            }
        }
    }

    // --- output (ADR-0024): where the fader feeds; the Master's is its device ---
    // Only for its label: the same words as the Edit header's Out button.
    TrackOutputButton {
        id: outputLabel
        visible: false
        sends: strip.sends
        io: strip.io
        row: strip.isBus ? -1 : strip.track
    }
    SectionHeader {
        id: outputHeader
        objectName: strip.isBus ? "masterOutputHeader" : "outputHeader" + strip.track
        anchors { left: parent.left; right: parent.right; top: sendArea.bottom
                  topMargin: 0 }
        label: "Output"
        shown: outputButton.visible
    }
    SButton {
        id: outputButton
        objectName: strip.isBus ? "masterOutput" : "output" + strip.track
        readonly property var info: strip.sends !== null && !strip.isBus && strip.track < strip.sends.strips.length
                                    ? strip.sends.strips[strip.track] : null
        anchors { left: parent.left; right: parent.right; top: outputHeader.bottom
                  topMargin: 0; leftMargin: Theme.space1; rightMargin: Theme.space1 }
        implicitHeight: strip.viewIO ? 16 : 0
        visible: strip.viewIO && strip.sends !== null && (strip.isBus || (info !== null && info.sends))
        bold: false
        fontPx: Theme.textCaption
        // The colour of the bus this strip feeds, as that bus strip wears it.
        readonly property int busIndex: info === null ? -1
            : strip.sends.auxes.findIndex(a => a.name === info.output && a.implicit !== true)
        kindColour: busIndex < 0 ? "transparent"
                                 : Theme.paletteColour(strip.sends.auxes[busIndex].colour >= 0
                                     ? strip.sends.auxes[busIndex].colour
                                     : (busIndex * 3 + 1) % Theme.paletteSize)
        Rectangle {
            objectName: strip.isBus ? "" : "outputBusBar" + strip.track
            visible: outputButton.busIndex >= 0
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 1 }
            height: 3
            color: outputButton.kindColour
        }
        text: strip.isBus ? sections.masterPairText : outputLabel.label
        available: !strip.isBus || sections.masterPairs.length > 1
        onClicked: strip.isBus ? sections.nextMasterPair() : strip.sends.openOutputChooser(strip.track)
    }
}
