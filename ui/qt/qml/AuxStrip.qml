// SPDX-License-Identifier: GPL-3.0-or-later
//
// An aux bus's return strip (ADR-0022 §1): the bus's input, its balance,
// its mute and solo, its own sends, its output, a fader and the name, laid
// out as ChannelStrip so every fader starts at the same height. It returns
// to its output, the Master or another bus (ADR-0024). Soloing it plays
// what feeds it. Its inserts A to J sit between its sum and its fader, and
// its two meters read what it sends on, after the fader (ADR-0244).
//
// Fader: drag (Ctrl for fine), Alt-click for 0 dB, click the readout to
// type a gain; the wheel moves it. Pan: AuxPan.qml. Solo and mute take the
// track strips' modifier clicks (SendModel::auxSoloClick). The x by the
// name removes the bus and the sends that feed it, one undo step.
import QtQuick
import Sonora

Rectangle {
    id: aux
    required property ShellModel shell
    required property SessionModel session
    required property SendModel sends
    // The Mix window's views; null where none is wired.
    property MixModel mixer: null
    // Null where no insert slots are wired.
    property InsertModel inserts: null
    property Item dragHost: null
    property int bus: 0
    // A group chip on the strip, as ChannelStrip's.
    signal groupClicked(int group)
    signal groupMenuRequested(int group, Item at)
    readonly property var groupTags: {
        session.groupList
        return session.groupsOfBus(bus)
    }
    // The set colour, or the one derived from the bus's place.
    readonly property color busColour: Theme.paletteColour(
        info.colour !== undefined && info.colour >= 0 ? info.colour : (bus * 3 + 1) % Theme.paletteSize)
    property var info: ({ name: "", gainDb: 0, gainText: "0.0", pan: 0, panText: "C", mute: false })
    readonly property string automationMode: info.automation !== undefined ? info.automation : "Read"
    // A volume lane plays under the fader as an offset on it (ADR-0373): the
    // cap stays the base, a tick and the readout show what is heard.
    readonly property var lane: bus < sends.auxLanes.length ? sends.auxLanes[bus] : null
    readonly property bool laneFader: lane !== null && lane.plays === true
    readonly property color laneColour: automationMode === "Read" ? Theme.automationRead : Theme.caution
    readonly property int strip: sends.trackCount + bus
    readonly property var stripInfo: strip < sends.strips.length ? sends.strips[strip] : null
    // InsertModel's rows are the tracks, then the returns, then the Master:
    // the same index as the send strips'.
    readonly property var insertInfo: inserts !== null && strip < inserts.strips.length - 1
                                      ? inserts.strips[strip] : null
    readonly property int firstInsert: viewInsertsAE ? 0 : 5
    // For the Mix window's insert drag, as ChannelStrip's.
    readonly property alias insertFrame: auxInsertFrame
    readonly property alias insertColumn: auxInsertColumn

    // The same height budget as ChannelStrip's, so every fader starts level.
    readonly property bool viewIO: mixer === null || mixer.showIO
    readonly property bool viewInsertsAE: mixer === null || mixer.showInsertsAE
    readonly property bool viewInsertsFJ: mixer !== null && mixer.showInsertsFJ
    readonly property bool viewSends: mixer === null || mixer.showSends
    readonly property int insertCount: (viewInsertsAE ? 5 : 0) + (viewInsertsFJ ? 5 : 0)
    readonly property bool expanded: viewInsertsFJ || (viewSends && sends.bank === 5)
    readonly property real faderFloor: Math.ceil(height * (expanded ? Theme.faderShareExpandedPercent
                                                                    : Theme.faderSharePercent) / 100)
    readonly property real chrome: insertsHeader.height + sendsHeader.height + outputHeader.height
    readonly property real room: height - (Theme.space2 + top.height) - chrome - 2 * Theme.space2
                                 - faderFloor - (Theme.space3 + Theme.space2)
                                 - (viewIO ? 16 : 0) - (18 + Theme.space2 + 22 + Theme.space1)
    readonly property real sendsHeight: viewSends ? 5 * Theme.insertSlotHeight + 4 : 0
    readonly property real insertsHeight: insertCount === 0 ? 0
        : Math.min(insertCount * Theme.insertSlotHeight + (insertCount - 1) + 2 + 12,
                   Math.max(Math.min(insertCount, Theme.stripMinSlots) * Theme.insertSlotHeight + 2 + 12,
                            room - sendsHeight))

    // FaderScale reads these of its strip: a return is never "selected" like a track.
    readonly property bool selected: false

    objectName: "aux" + bus
    // A tooltip is wider than a strip, as ChannelStrip's.
    z: stateRow.hovered ? 1 : 0
    color: Theme.panel
    radius: Theme.radius
    border.color: Theme.borderSubtle

    // A kind badge and the bus's name on a tinted band, so a return does not
    // pass for a track. An output path plays on the device; the rest are Aux
    // Inputs, the bus and its return strip being one object (ADR-0022).
    readonly property bool isPath: info.path === true
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 1 }
        height: 3
        radius: Theme.radiusSmall
        color: badge.kindColour
    }

    Column {
        id: top
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: Theme.space2 }
        spacing: Theme.space2

        // The height of ChannelStrip's tag row, when the session has a VCA or a folder.
        Item {
            visible: aux.mixer !== null && (aux.mixer.vcas.length > 0 || aux.mixer.folders.length > 0)
            width: 1
            height: 12
        }
        Rectangle {
            id: band
            objectName: "auxBand" + aux.bus
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 2 * Theme.space1
            height: 16
            radius: Theme.radiusSmall
            color: Qt.rgba(badge.kindColour.r, badge.kindColour.g, badge.kindColour.b, 0.14)
            KindBadge {
                id: badge
                objectName: "auxKind" + aux.bus
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                kind: aux.isPath ? "bus" : "aux"
            }
            Text {
                anchors { left: badge.right; leftMargin: Theme.space1; right: parent.right; rightMargin: 2
                          verticalCenter: parent.verticalCenter }
                visible: aux.width >= 90
                elide: Text.ElideRight
                text: aux.info.name
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }

        AuxPan {
            aux: aux
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 2 * Theme.space2
        }

        // Mute, solo and the automation mode side by side, then the group
        // chips in the height of a track's selector: the fader starts level.
        Row {
            id: stateRow
            // Over the rows below, where the tooltips drop.
            z: 1
            readonly property bool hovered: muteButton.hovered || soloButton.hovered
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 2 * Theme.space1
            spacing: 2
            SButton {
                id: muteButton
                objectName: "auxMute" + aux.bus
                text: "M"; implicitWidth: 22; implicitHeight: 18; fontPx: Theme.textCaption
                active: aux.info.mute; activeColour: Theme.mute
                tip: "Mute. Alt: every return"; tipDelay: 700
                onClicked: (m) => aux.sends.auxMuteClick(aux.bus, m.modifiers)
            }
            SButton {
                id: soloButton
                objectName: "auxSolo" + aux.bus
                text: "S"; implicitWidth: 22; implicitHeight: 18; fontPx: Theme.textCaption
                active: aux.info.solo === true; activeColour: Theme.solo
                border.color: active ? Qt.darker(Theme.solo, 1.15) : aux.info.implicitSolo === true ? Theme.solo : Theme.borderSubtle
                tip: "Solo. Shift: only this one. Alt: every return"
                tipDelay: 700
                onClicked: (m) => aux.sends.auxSoloClick(aux.bus, m.modifiers)
            }
            AutomationModeButton {
                objectName: "auxAutoMode" + aux.bus
                visible: aux.mixer !== null
                width: Math.max(0, stateRow.width - 2 * (22 + stateRow.spacing))
                height: 18
                shell: aux.shell
                mixer: aux.mixer
                track: -1
                mode: aux.automationMode
                modes: ["Off", "Read", "Touch"]
                choice: (m) => aux.sends.setAuxAutomation(aux.bus, m)
            }
        }
        // The group chips.
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width
            height: 16
            GroupTags {
                objectName: "auxGroups" + aux.bus
                anchors.centerIn: parent
                visible: aux.groupTags.length > 0
                groups: aux.groupTags
                onGroupClicked: (g) => aux.groupClicked(g)
                onMenuRequested: (g, at) => aux.groupMenuRequested(g, at)
            }
        }
    }

    SectionHeader {
        id: insertsHeader
        objectName: "auxInsertsHeader" + aux.bus
        anchors { left: parent.left; right: parent.right; top: top.bottom }
        label: "Inserts"
        shown: aux.insertCount > 0
    }
    Item {
        id: insertArea
        objectName: "auxInserts" + aux.bus
        anchors { left: parent.left; right: parent.right; top: insertsHeader.bottom
                  leftMargin: Theme.space1; rightMargin: Theme.space1 }
        height: aux.insertsHeight
        ScrollFrame {
            id: auxInsertFrame
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: auxDelay.top }
            contentHeight: auxInsertColumn.height
            Column {
                id: auxInsertColumn
                width: parent.width
                spacing: 1
                Repeater {
                    model: aux.inserts === null ? 0 : aux.insertCount
                    InsertSlot {
                        required property int index
                        width: auxInsertColumn.width
                        inserts: aux.inserts
                        dragHost: aux.dragHost
                        track: aux.strip
                        slot: aux.firstInsert + index
                        info: aux.insertInfo !== null ? aux.insertInfo.slots[slot]
                                                      : ({ present: false, letter: String.fromCharCode(65 + slot) })
                    }
                }
            }
        }
        Text {
            id: auxDelay
            objectName: "auxDelay" + aux.bus
            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
            height: 12
            text: aux.insertInfo !== null ? aux.insertInfo.latencyText : ""
            color: aux.insertInfo !== null && aux.insertInfo.latency > 0 ? Theme.textSecondary : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
        }
    }

    SectionHeader {
        id: sendsHeader
        objectName: "auxSendsHeader" + aux.bus
        anchors { left: parent.left; right: parent.right; top: insertArea.bottom }
        label: "Sends"
        shown: aux.viewSends
        note: aux.sends.bank === 5 ? "F-J" : "A-E"
    }
    Item {
        id: sendArea
        anchors { left: parent.left; right: parent.right; top: sendsHeader.bottom; topMargin: 0
                  leftMargin: Theme.space1; rightMargin: Theme.space1 }
        height: aux.sendsHeight
        visible: aux.viewSends
        ScrollFrame {
            anchors.fill: parent
            contentHeight: 5 * Theme.insertSlotHeight + 4
            Column {
                width: parent.width
                spacing: 1
                Repeater {
                    model: 5
                    SendSlot {
                        required property int index
                        width: sendArea.width
                        sends: aux.sends
                        stripIndex: aux.strip
                        slot: aux.sends.bank + index
                        info: aux.stripInfo !== null ? aux.stripInfo.slots[aux.sends.bank + index]
                                                     : ({ present: false, letter: String.fromCharCode(65 + aux.sends.bank + index) })
                    }
                }
            }
        }
    }

    SectionHeader {
        id: outputHeader
        objectName: "auxOutputHeader" + aux.bus
        anchors { left: parent.left; right: parent.right; top: sendArea.bottom }
        label: "Output"
        shown: aux.viewIO
    }
    SButton {
        id: outputButton
        objectName: "auxOutput" + aux.bus
        anchors { left: parent.left; right: parent.right; top: outputHeader.bottom
                  topMargin: 0; leftMargin: Theme.space1; rightMargin: Theme.space1 }
        implicitHeight: aux.viewIO ? 16 : 0
        visible: aux.viewIO
        bold: false
        fontPx: Theme.textCaption
        text: aux.info.output !== undefined ? aux.info.output : "Master"
        onClicked: aux.sends.openOutputChooser(aux.strip)
    }

    Item {
        id: faderArea
        objectName: "auxFaderZone" + aux.bus
        anchors { left: parent.left; right: parent.right; top: outputButton.bottom; bottom: readout.top
                  topMargin: Theme.space3; bottomMargin: Theme.space2 }
        readonly property real capH: 26
        readonly property real travel: height - capH
        // The fader's own dB marks, as the tracks' (0 dB is the heavy tick),
        // so the cap is read against its scale and not the meter's.
        FaderScale { strip: aux; capH: faderArea.capH; travel: faderArea.travel; slotX: slotWell.x }
        Rectangle {
            id: slotWell
            x: parent.width * 0.5 - width / 2
            y: faderArea.capH / 2
            width: 4
            height: faderArea.travel
            radius: 2
            color: Theme.sunken
            border.color: Theme.borderSubtle
        }
        Rectangle {
            width: Math.min(28, aux.width * 0.36)
            height: faderArea.capH
            x: slotWell.x + slotWell.width / 2 - width / 2
            y: (1 - aux.session.faderPosition(aux.info.gainDb)) * faderArea.travel
            radius: Theme.radius
            color: Theme.hover
            border.color: Theme.borderStrong
            Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top; margins: 1 } height: 1; color: Theme.highlight }
            Rectangle { anchors.centerIn: parent; width: parent.width - 6; height: 2; color: Theme.text }
        }
        Rectangle {
            objectName: "auxEffectiveTick" + aux.bus
            visible: aux.laneFader
            width: 6; height: 2
            x: slotWell.x + slotWell.width + 3
            y: aux.laneFader ? (1 - aux.session.faderPosition(aux.lane.gainDb)) * faderArea.travel
                               + faderArea.capH / 2 - 1 : 0
            color: aux.laneColour
        }
        MouseArea {
            objectName: "auxFader" + aux.bus
            x: slotWell.x - 18; width: 36 + slotWell.width
            height: parent.height
            property real lastY: 0
            onPressed: (m) => {
                lastY = m.y
                if (m.modifiers & Qt.AltModifier) aux.sends.resetAuxGain(aux.bus)
                else aux.sends.beginAuxRide(aux.bus)
            }
            onReleased: aux.sends.endAuxRide(aux.bus)
            onCanceled: aux.sends.endAuxRide(aux.bus)
            Component.onDestruction: aux.sends.endAuxRide(aux.bus)
            onPositionChanged: (m) => {
                if (!pressed || (m.modifiers & Qt.AltModifier)) return
                aux.sends.auxFaderDrag(aux.bus, m.y - lastY, faderArea.travel,
                                       (m.modifiers & Qt.ControlModifier) !== 0)
                lastY = m.y
            }
            // The wheel over the fader moves the fader and never the window.
            onWheel: (w) => {
                const dy = -w.angleDelta.y / 120 * 4
                if (dy !== 0) aux.sends.wheelAuxRide(aux.bus, dy, faderArea.travel,
                                                     (w.modifiers & Qt.ControlModifier) !== 0)
            }
        }
        PeakReadout {
            objectName: "auxPeak" + aux.bus
            anchors { right: parent.right; rightMargin: 1 }
            y: faderArea.travel + 19
            shell: aux.shell
            kind: 1
            index: aux.bus
        }
    }

    // The return's left and right after its fader (state layout 10); with
    // the engine gone the meters say so themselves.
    LevelMeter {
        id: auxMeters
        anchors { right: faderArea.right; rightMargin: 1 }
        y: faderArea.y + faderArea.capH / 2 - 4
        height: faderArea.travel + 8
        width: implicitWidth
        source: aux.shell
        auxBus: aux.bus
        channels: 2
        barWidth: 6
        showTicks: aux.width >= 90
        showLabels: aux.width >= 56
        leftName: "auxMeterL" + aux.bus
        rightName: "auxMeterR" + aux.bus
    }

    Rectangle {
        id: readout
        anchors { horizontalCenter: parent.horizontalCenter; bottom: nameplate.top; bottomMargin: Theme.space2 }
        width: parent.width - 2 * Theme.space1
        height: 18
        radius: Theme.radiusSmall
        color: Theme.sunken
        ValueField {
            id: gainField
            objectName: "auxGainValue" + aux.bus
            anchors.fill: parent
            shell: aux.shell
            text: aux.laneFader ? aux.lane.gainText : aux.info.gainText
            textColour: aux.laneFader ? aux.laneColour : aux.info.gainDb > 0.05 ? Theme.caution : Theme.text
            onSubmitted: (t) => { if (aux.sends.setAuxGainText(aux.bus, t)) gainField.finish() }
        }
    }
    Rectangle {
        id: nameplate
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.space1 }
        height: 22
        radius: Theme.radiusSmall
        color: Theme.raised
        // The colour its members' Out buttons wear (StripSections.qml).
        Rectangle {
            objectName: "auxBusBar" + aux.bus
            visible: !aux.isPath
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: 4
            color: aux.busColour
        }
        Text {
            id: nameText
            objectName: "auxName" + aux.bus
            anchors { left: parent.left; right: remove.left; top: parent.top; bottom: parent.bottom; margins: 2 }
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: aux.info.name
            color: Theme.text
            visible: !nameEdit.visible
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            // Double-click to rename, right-click for colour and groups.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (mouse) => { if (mouse.button === Qt.RightButton) busMenu.show(nameplate) }
                onDoubleClicked: { nameEdit.text = aux.info.name; nameEdit.visible = true; nameEdit.forceActiveFocus(); nameEdit.selectAll() }
            }
        }
        TextInput {
            id: nameEdit
            objectName: "auxNameEdit" + aux.bus
            visible: false
            anchors { left: parent.left; right: remove.left; top: parent.top; bottom: parent.bottom; margins: 2 }
            horizontalAlignment: TextInput.AlignHCenter
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            selectByMouse: true
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            function commit() { if (visible) { visible = false; aux.sends.renameBus(aux.bus, text) } }
            onAccepted: commit()
            onActiveFocusChanged: if (!activeFocus) commit()
            Keys.onEscapePressed: visible = false
        }
        SButton {
            id: remove
            objectName: "auxRemove" + aux.bus
            anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: 2 }
            text: "×"; implicitWidth: 16; implicitHeight: 16; fontPx: Theme.textCaption; bold: false
            onClicked: aux.sends.removeBus(aux.bus)
        }
    }
    BusMenu {
        id: busMenu
        objectName: "busMenu" + aux.bus
        owner: aux
        session: aux.session
        bus: aux.bus
    }
}
