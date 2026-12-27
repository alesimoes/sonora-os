// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > I/O Setup (Pro Tools Reference Guide, I/O Setup): the hardware
// inputs and outputs by name on the left, each audio track's input picked
// from those names on the right (IoSetupModel). A name is typed in place
// and kept for this machine; Return keeps it, Escape takes it back. A track
// whose input is not connected says so in its row, in the alarm colour: a
// meter at zero there is not silence. A refusal stays in the window until
// the next action.
//
// Output paths (ADR-0060) are named below the outputs: each plays on a pair
// of them, and is picked as a strip's output in the Mix window like a bus.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property ShellModel shell
    required property IoSetupModel io
    property Item mover: win
    // The track row whose input list is open; -1: none.
    // The output path whose pair list is open; -1: none.
    property int pathPicking: -1
    // "input", "output", "bus" or "main": the tab shown.
    property string tab: "input"
    // The first start of `width` no other path or the Master plays on, else the first.
    function newPath(width) {
        for (let i = 0; i < io.pairs.length; ++i) {
            if (io.pairs[i].width === width && io.pairs[i].by.length === 0) {
                io.addPathWidth("", io.pairs[i].pair, width)
                return
            }
        }
        io.addPathWidth("", 0, width)
    }
    readonly property int rowHeight: 24
    readonly property int listRows: 18

    width: 760
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: io.open
    onVisibleChanged: if (!visible) { picker.close(); pathPicking = -1 }

    MouseArea { anchors.fill: parent; onClicked: { picker.close(); win.pathPicking = -1 } }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    component Caption: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    // One hardware port: its number, and its name, typed in place.
    component PortRow: Item {
        id: port
        property int slot: 0
        property string name
        property bool renamed: false
        property bool input: true
        width: parent ? parent.width : 0
        height: win.rowHeight
        Text {
            width: 36
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: Text.AlignRight
            text: port.slot + 1
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Rectangle {
            x: 44
            width: parent.width - 44
            height: win.rowHeight - 4
            anchors.verticalCenter: parent.verticalCenter
            radius: Theme.radiusSmall
            color: field.activeFocus ? Theme.window : Theme.sunken
            border.color: field.activeFocus ? Theme.accent : Theme.borderSubtle
            TextInput {
                id: field
                objectName: (port.input ? "ioInputName" : "ioOutputName") + port.slot
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                text: port.name
                maximumLength: 32
                color: port.renamed ? Theme.text : Theme.textSecondary
                selectionColor: Theme.selectionFill
                selectedTextColor: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                function keep() {
                    if (text === port.name) return
                    const ok = port.input ? win.io.renameInput(port.slot, text)
                                          : win.io.renameOutput(port.slot, text)
                    // Refused, or trimmed: the field shows what is kept.
                    text = Qt.binding(() => port.name)
                    if (ok) focus = false
                }
                onActiveFocusChanged: {
                    win.shell.setTextEntry(activeFocus)
                    if (!activeFocus) keep()
                }
                Keys.onReturnPressed: keep()
                Keys.onEnterPressed: keep()
                Keys.onEscapePressed: {
                    text = Qt.binding(() => port.name)
                    focus = false
                }
            }
        }
    }

    DialogColumn {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        room: win.mover.parent
        mover: win.mover

        head: [
        // --- title: drag to move ---
        Item {
            width: parent.width
            height: 22
            MouseArea {
                anchors.fill: parent
                property point grab
                onPressed: (m) => grab = Qt.point(m.x, m.y)
                onPositionChanged: (m) => {
                    const room = win.mover.parent
                    win.mover.x = Math.max(0, Math.min(room.width - win.width, win.mover.x + m.x - grab.x))
                    win.mover.y = Math.max(0, Math.min(room.height - win.height, win.mover.y + m.y - grab.y))
                }
            }
            Text {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                text: "I/O Setup"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "ioSetupClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.io.open = false
            }
        },
        Text {
            objectName: "ioSetupWhat"
            width: parent.width
            wrapMode: Text.Wrap
            text: win.io.known
                  ? "Name what is plugged into each input, then pick a track's input by its name. "
                    + "The names are kept for this machine; which input a track records is saved with the session."
                  : "The engine is not answering, so which inputs this interface has is not known. "
                    + "Nothing is listed until it answers."
            color: win.io.known ? Theme.textSecondary : Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        },
        // Pro Tools' I/O Setup tabs: Input, Output, Bus.
        Row {
            spacing: Theme.space1
            Repeater {
                model: [["input", "Input"], ["output", "Output"], ["bus", "Bus"], ["main", "Main"]]
                SButton {
                    required property var modelData
                    objectName: "ioTab" + modelData[1]
                    implicitWidth: 72
                    implicitHeight: 22
                    bold: false
                    text: modelData[1]
                    active: win.tab === modelData[0]
                    onClicked: { picker.close(); win.pathPicking = -1; column.toTop(); win.tab = modelData[0] }
                }
            }
        }
        ]

        Row {
            width: parent.width
            spacing: Theme.space4

            // --- the hardware ---
            Column {
                visible: win.tab === "input" || win.tab === "output"
                width: 300
                spacing: Theme.space1
                Caption {
                    objectName: "ioInputsCaption"
                    visible: win.tab === "input"
                    text: "INPUTS" + (win.io.known ? "  ·  " + win.io.inputs.length + " CONNECTED" : "")
                }
                Flickable {
                    id: inputList
                    visible: win.tab === "input"
                    width: parent.width
                    height: Math.min(win.io.inputs.length, win.listRows) * win.rowHeight
                    contentHeight: inputColumn.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Column {
                        id: inputColumn
                        width: inputList.width
                        Repeater {
                            model: win.io.inputs
                            PortRow {
                                required property var modelData
                                slot: modelData.number - 1
                                name: modelData.name
                                renamed: modelData.renamed
                                input: true
                            }
                        }
                    }
                }
                Caption {
                    visible: win.tab === "output"
                    text: "OUTPUTS" + (win.io.outputs.length > 0 ? "  ·  " + win.io.outputs.length + " OPEN" : "")
                }
                Repeater {
                    model: win.io.outputs
                    PortRow {
                        visible: win.tab === "output"
                        required property var modelData
                        slot: modelData.number - 1
                        name: modelData.name
                        renamed: modelData.renamed
                        input: false
                    }
                }
                Text {
                    visible: win.tab === "output" && win.io.outputs.length === 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "The engine has not said which outputs it opened."
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Item { width: 1; height: Theme.space2; visible: win.tab === "output" }
                Row {
                    visible: win.tab === "output"
                    spacing: Theme.space2
                    Caption {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "OUTPUT PATHS" + (win.io.paths.length > 0 ? "  ·  " + win.io.paths.length : "")
                    }
                    SButton {
                        objectName: "ioPathNew"
                        implicitHeight: 20
                        bold: false
                        fontPx: Theme.textCaption
                        text: "New Path"
                        available: win.io.outputs.length >= 2
                        onClicked: { win.pathPicking = -1; win.newPath(2) }
                    }
                    SButton {
                        objectName: "ioPathNewMono"
                        implicitHeight: 20
                        bold: false
                        fontPx: Theme.textCaption
                        text: "New Mono Path"
                        available: win.io.outputs.length >= 1
                        onClicked: { win.pathPicking = -1; win.newPath(1) }
                    }
                }
                Repeater {
                    model: win.io.paths
                    Column {
                        id: pathItem
                        visible: win.tab === "output"
                        required property var modelData
                        width: parent.width
                        spacing: 2
                        Row {
                            spacing: Theme.space1
                            Rectangle {
                                width: 110
                                height: win.rowHeight - 4
                                radius: Theme.radiusSmall
                                color: pathName.activeFocus ? Theme.window : Theme.sunken
                                border.color: pathName.activeFocus ? Theme.accent : Theme.borderSubtle
                                TextInput {
                                    id: pathName
                                    objectName: "ioPathName" + pathItem.modelData.row
                                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                                    verticalAlignment: TextInput.AlignVCenter
                                    clip: true
                                    text: pathItem.modelData.name
                                    maximumLength: 64
                                    color: Theme.text
                                    selectionColor: Theme.selectionFill
                                    selectedTextColor: Theme.text
                                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                                    function keep() {
                                        if (text === pathItem.modelData.name) return
                                        const ok = win.io.renamePath(pathItem.modelData.row, text)
                                        text = Qt.binding(() => pathItem.modelData.name)
                                        if (ok) focus = false
                                    }
                                    onActiveFocusChanged: {
                                        win.shell.setTextEntry(activeFocus)
                                        if (!activeFocus) keep()
                                    }
                                    Keys.onReturnPressed: keep()
                                    Keys.onEnterPressed: keep()
                                    Keys.onEscapePressed: {
                                        text = Qt.binding(() => pathItem.modelData.name)
                                        focus = false
                                    }
                                }
                            }
                            SButton {
                                objectName: "ioPathWidth" + pathItem.modelData.row
                                implicitWidth: 52
                                implicitHeight: win.rowHeight - 4
                                bold: false
                                fontPx: Theme.textCaption
                                text: pathItem.modelData.widthText
                                onClicked: win.io.setPathWidth(pathItem.modelData.row, pathItem.modelData.width === 1 ? 2 : 1)
                            }
                            SButton {
                                objectName: "ioPathPair" + pathItem.modelData.row
                                width: 140
                                implicitHeight: win.rowHeight - 4
                                alignLeft: true
                                bold: false
                                text: pathItem.modelData.pairText + "  ▾"
                                active: win.pathPicking === pathItem.modelData.row
                                onClicked: {
                                    win.io.dismissRefusal()
                                    win.pathPicking = win.pathPicking === pathItem.modelData.row ? -1 : pathItem.modelData.row
                                }
                            }
                            SButton {
                                objectName: "ioPathRemove" + pathItem.modelData.row
                                implicitWidth: 22
                                implicitHeight: win.rowHeight - 4
                                bold: false
                                text: "×"
                                onClicked: { win.pathPicking = -1; win.io.removePath(pathItem.modelData.row) }
                            }
                        }
                        Text {
                            readonly property var path: pathItem.modelData
                            visible: text.length > 0
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: path.note.length > 0 ? path.note
                                  : path.strips > 0 ? path.strips + " strip" + (path.strips === 1 ? "" : "s") + " routed here"
                                  : ""
                            color: path.note.length > 0 ? Theme.alarm : Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                        }
                        // The pairs of outputs, under the path being moved.
                        Flow {
                            visible: win.pathPicking === pathItem.modelData.row
                            width: parent.width
                            spacing: Theme.space1
                            Repeater {
                                model: win.io.pairs
                                SButton {
                                    required property var modelData
                                    visible: modelData.width === pathItem.modelData.width
                                    objectName: "ioPathPick" + modelData.width + "_" + modelData.pair
                                    implicitHeight: 20
                                    bold: false
                                    fontPx: Theme.textCaption
                                    text: modelData.text + (modelData.by.length > 0 ? "  (" + modelData.by + ")" : "")
                                    available: !modelData.taken
                                    onClicked: {
                                        const row = win.pathPicking
                                        win.pathPicking = -1
                                        win.io.setPathPair(row, modelData.pair)
                                    }
                                }
                            }
                        }
                    }
                }
                Text {
                    visible: win.tab === "output" && win.io.paths.length === 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "None. A path plays a bus on a pair of outputs of its own, such as headphones."
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            // --- the aux buses, numbered; they are made and named in the Mix window ---
            Column {
                visible: win.tab === "bus"
                width: 300
                spacing: Theme.space1
                Caption {
                    objectName: "ioBusesCaption"
                    text: "BUSES" + (win.io.buses.length > 0 ? "  ·  " + win.io.buses.length : "")
                }
                Repeater {
                    model: win.io.buses
                    Item {
                        required property var modelData
                        width: 300
                        height: win.rowHeight
                        Text {
                            width: 36
                            anchors.verticalCenter: parent.verticalCenter
                            horizontalAlignment: Text.AlignRight
                            text: modelData.number
                            color: Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                        }
                        Text {
                            objectName: "ioBusName" + (modelData.number - 1)
                            x: 44
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.name + "  ·  " + modelData.strips + (modelData.strips === 1 ? " strip" : " strips")
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                    }
                }
                Text {
                    visible: win.io.buses.length === 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "None. A bus is made from a send or an Aux Input track."
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            // --- the Main: the Master's own pair of outputs ---
            Column {
                visible: win.tab === "main"
                width: parent.width
                spacing: Theme.space1
                Caption { objectName: "ioMainCaption"; text: "MAIN OUTPUT" }
                Flow {
                    width: parent.width
                    spacing: Theme.space1
                    Repeater {
                        model: win.io.pairs
                        SButton {
                            required property var modelData
                            visible: modelData.width === 2
                            objectName: "ioMainPick" + modelData.pair
                            implicitHeight: 22
                            bold: false
                            fontPx: Theme.textSmall
                            text: modelData.text
                            active: win.io.masterPair === modelData.pair
                            onClicked: win.io.setMasterPair(modelData.pair)
                        }
                    }
                }
                Text {
                    visible: win.io.outputs.length < 2
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "The engine has not said which outputs it opened."
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            // --- each track's input ---
            Column {
                visible: win.tab === "input"
                width: parent.width - 300 - Theme.space4
                spacing: Theme.space1
                Caption { text: "TRACK INPUTS" }
                Flickable {
                    id: trackList
                    width: parent.width
                    height: Math.min(win.io.tracks.length, win.listRows) * win.rowHeight
                    contentHeight: trackColumn.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Column {
                        id: trackColumn
                        width: trackList.width
                        Repeater {
                            model: win.io.tracks
                            Item {
                                required property var modelData
                                width: trackColumn.width
                                height: win.rowHeight
                                Text {
                                    width: 120
                                    anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideRight
                                    text: modelData.name
                                    color: Theme.text
                                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                                }
                                SButton {
                                    id: inputButton
                                    objectName: "ioTrackInput" + modelData.row
                                    x: 128
                                    width: 150
                                    implicitHeight: win.rowHeight - 4
                                    anchors.verticalCenter: parent.verticalCenter
                                    alignLeft: true
                                    bold: false
                                    text: modelData.inputText + (modelData.audio ? "  ▾" : "")
                                    available: modelData.audio && win.io.known
                                    active: picker.row === modelData.row
                                    onClicked: {
                                        if (!modelData.audio) {
                                            win.io.dismissRefusal()
                                            win.io.setTrackInput(modelData.row, 0)
                                            return
                                        }
                                        picker.open(inputButton, modelData.row)
                                    }
                                }
                                Text {
                                    objectName: "ioTrackNote" + modelData.row
                                    x: 286
                                    width: parent.width - 286
                                    anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideRight
                                    text: modelData.note
                                    color: Theme.alarm
                                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                                }
                            }
                        }
                    }
                }
            }
        }

        foot: Text {
            objectName: "ioSetupRefusal"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: win.io.refusal
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    // --- the input list of one track, under its button ---
    InputPicker {
        id: picker
        anchors.fill: parent
        io: win.io
    }
}
