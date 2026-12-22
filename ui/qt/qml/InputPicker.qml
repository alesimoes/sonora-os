// SPDX-License-Identifier: GPL-3.0-or-later
//
// The list of the interface's inputs for one track: a click on an input
// calls IoSetupModel::setTrackInput(), which owns every rule (a stereo track
// takes the pair, past the last input, an armed track while a take records).
// One list for I/O Setup, the Edit window's headers and the Mix strips; the
// host calls open() with the button it hangs under. Where `notice` is set a
// refusal stays on screen until dismissed, since the I/O Setup window is not
// there to hold it. The New Tracks dialog opens it with openFor() for a row
// whose tracks do not exist yet: a stereo row lists the pairs, "Auto" goes
// back to the next free inputs, and a pick is the inputPicked signal.
import QtQuick
import Sonora

Item {
    id: picker
    required property IoSetupModel io
    property bool notice: false
    // The track row being picked for; -1 is closed.
    property int row: -1
    property Item target: null
    // Read through `multiple` so a report that arrives later regroups the list.
    readonly property var groups: {
        // A row's pairs are one list: the interfaces' headings number single inputs.
        if (forRow || typeof interfaces === "undefined") return [{ name: "", first: 0, count: entries.length }]
        const known = interfaces.multiple
        // Counted over `entries`, not io.inputs: both change with the inputs,
        // and a count that runs ahead of the list makes delegates read past it.
        return interfaces.inputGroups(entries.length)
    }
    readonly property var info: row >= 0 && row < io.tracks.length ? io.tracks[row] : null
    // openFor(): the channels of the row being picked for (0: a track's row),
    // and its picked first input (-1: auto).
    property int pickChannels: 0
    property int pickInput: -1
    property string pickTitle: ""
    readonly property bool forRow: pickChannels > 0
    readonly property int channels: forRow ? pickChannels : info !== null ? Math.max(1, info.channels) : 1
    readonly property int current: forRow ? pickInput : info !== null ? info.input : -1
    // A stereo row picks a pair: In 1-2, In 3-4, or the device's own
    // "ADAT 1-2" (IoSetupModel.inputLabel).
    readonly property var entries: {
        const all = io.inputs
        if (!forRow || pickChannels < 2) return all
        const pairs = []
        for (let i = 0; i + 1 < all.length; i += 2) {
            pairs.push({ number: all[i].number, name: io.inputLabel(i, 2), renamed: false })
        }
        return pairs
    }
    signal inputPicked(int input)

    function open(item, trackRow) {
        io.dismissRefusal()
        if (row === trackRow) { row = -1; return }
        target = item
        row = trackRow
    }
    function close() {
        // A row's pick hands the keys back to the field it opened from.
        if (forRow && target !== null) target.forceActiveFocus()
        row = -1
        pickChannels = 0
    }
    function openFor(item, channels, input, title) {
        io.dismissRefusal()
        target = item
        pickTitle = title
        pickInput = input
        pickChannels = channels
        panel.forceActiveFocus()
    }
    function pick(input) {
        const r = row
        const rowPick = forRow
        close()
        if (rowPick) inputPicked(input); else io.setTrackInput(r, input)
    }

    visible: row >= 0 || forRow || (notice && io.refusal.length > 0)
    z: 50

    MouseArea {
        anchors.fill: parent
        enabled: picker.row >= 0 || picker.forRow
        onClicked: picker.close()
    }

    Rectangle {
        id: panel
        objectName: "ioInputPicker"
        visible: picker.row >= 0 || picker.forRow
        Keys.onEscapePressed: picker.close()
        width: 3 * 120 + 2 * Theme.space1 + 2 * Theme.space2
        height: pickerColumn.implicitHeight + 2 * Theme.space2
        radius: Theme.radius
        color: Theme.raised
        border.color: Theme.borderStrong
        readonly property point at: picker.target !== null
                                    ? picker.target.mapToItem(picker, 0, picker.target.height)
                                    : Qt.point(0, 0)
        x: Math.max(0, Math.min(picker.width - width - Theme.space2, at.x))
        y: Math.max(0, Math.min(picker.height - height - Theme.space2, at.y))
        MouseArea { anchors.fill: parent }
        Column {
            id: pickerColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
            spacing: Theme.space1
            Text {
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                text: picker.forRow ? picker.pickTitle.toUpperCase()
                    : picker.info ? (picker.info.channels > 1
                                     ? picker.info.name.toUpperCase() + " RECORDS " + picker.info.channels
                                       + " INPUTS FROM"
                                     : picker.info.name.toUpperCase() + " RECORDS FROM")
                                  : ""
            }
            // Pro Tools' input selector has an Input section and a Bus one;
            // a track cannot take its input from a bus in the model, so only
            // the Input section is offered.
            Text {
                objectName: "ioPickSectionInput"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                text: "INPUT"
            }
            SButton {
                objectName: "ioPickAuto"
                visible: picker.forRow
                width: 120
                implicitHeight: 22
                alignLeft: true
                bold: false
                text: "Auto"
                active: picker.current < 0
                onClicked: picker.pick(-1)
            }
            // With two or more interfaces the inputs are listed under "Interface N"
            // headings, numbered across them as the engine numbers them.
            Repeater {
                model: picker.groups
                Column {
                    id: group
                    required property var modelData
                    required property int index
                    spacing: Theme.space1
                    Text {
                        objectName: "ioPickInterface" + group.index
                        visible: group.modelData.name.length > 0
                        text: group.modelData.name.toUpperCase()
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                    }
                    Grid {
                        columns: 3
                        spacing: Theme.space1
                        Repeater {
                            // Never past the list, whatever the groups say while the inputs change.
                            model: Math.max(0, Math.min(group.modelData.count,
                                                        picker.entries.length - group.modelData.first))
                            SButton {
                                required property int index
                                // A stand-in while a delegate outlives its entry: no TypeError, no button.
                                readonly property var input: picker.entries[group.modelData.first + index]
                                                             || ({ number: 0, name: "", renamed: false })
                                readonly property bool present: input.number > 0
                                visible: present
                                objectName: present ? "ioPick" + (input.number - 1) : ""
                                width: 120
                                implicitHeight: 22
                                alignLeft: true
                                bold: false
                                // A number alone until I/O Setup gives the input a name.
                                text: input.renamed ? input.number + "  " + input.name : input.name
                                active: picker.current === input.number - 1
                                // A stereo track cannot start where its pair would pass the last input.
                                available: (picker.info === null && !picker.forRow)
                                           || input.number - 1 + picker.channels <= picker.io.inputs.length
                                onClicked: picker.pick(input.number - 1)
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        objectName: "inputRefusal"
        visible: picker.notice && picker.io.refusal.length > 0
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: Theme.space4 }
        width: Math.min(parent.width - 2 * Theme.space4, 520)
        height: refusalText.implicitHeight + 2 * Theme.space2
        radius: Theme.radius
        color: Theme.raised
        border.color: Theme.alarm
        Text {
            id: refusalText
            anchors { left: parent.left; right: closeNotice.left; verticalCenter: parent.verticalCenter; margins: Theme.space2 }
            wrapMode: Text.Wrap
            text: picker.io.refusal
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            id: closeNotice
            objectName: "inputRefusalClose"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter; margins: Theme.space2 }
            implicitWidth: 22; implicitHeight: 22
            text: "×"
            onClicked: picker.io.dismissRefusal()
        }
    }
}
