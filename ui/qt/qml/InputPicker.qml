// SPDX-License-Identifier: GPL-3.0-or-later
//
// The list of the interface's inputs for one track: a click on an input
// calls IoSetupModel::setTrackInput(), which owns every rule (a stereo track
// takes the pair, past the last input, an armed track while a take records).
// One list for I/O Setup, the Edit window's headers and the Mix strips; the
// host calls open() with the button it hangs under. Where `notice` is set a
// refusal stays on screen until dismissed, since the I/O Setup window is not
// there to hold it.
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
        if (typeof interfaces === "undefined") return [{ name: "", first: 0, count: io.inputs.length }]
        const known = interfaces.multiple
        return interfaces.inputGroups(io.inputs.length)
    }
    readonly property var info: row >= 0 && row < io.tracks.length ? io.tracks[row] : null

    function open(item, trackRow) {
        io.dismissRefusal()
        if (row === trackRow) { row = -1; return }
        target = item
        row = trackRow
    }
    function close() { row = -1 }

    visible: row >= 0 || (notice && io.refusal.length > 0)
    z: 50

    MouseArea {
        anchors.fill: parent
        enabled: picker.row >= 0
        onClicked: picker.close()
    }

    Rectangle {
        objectName: "ioInputPicker"
        visible: picker.row >= 0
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
                text: picker.info ? (picker.info.channels > 1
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
                            model: group.modelData.count
                            SButton {
                                required property int index
                                readonly property var input: picker.io.inputs[group.modelData.first + index]
                                objectName: "ioPick" + (input.number - 1)
                                width: 120
                                implicitHeight: 22
                                alignLeft: true
                                bold: false
                                // A number alone until I/O Setup gives the input a name.
                                text: input.renamed ? input.number + "  " + input.name : input.name
                                active: picker.info !== null && picker.info.input === input.number - 1
                                // A stereo track cannot start where its pair would pass the last input.
                                available: picker.info === null
                                           || input.number - 1 + Math.max(1, picker.info.channels) <= picker.io.inputs.length
                                onClicked: {
                                    const r = picker.row
                                    picker.row = -1
                                    picker.io.setTrackInput(r, input.number - 1)
                                }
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
