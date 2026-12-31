// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track > New... (ADR-0274): one grid row per kind of track,
//   count | Mono/Stereo | type | input (auto) | output | name | -
// below the selected track in row order. Return creates, Esc cancels, Tab
// walks the fields; Space or the arrows change a choice; + adds a row and -
// removes the focused one. The Input column opens the shared InputPicker
// (auto shows where the next free inputs land, a pick overrides it; a stereo
// row picks a pair); an aux input's input is its own bus. The Output column
// lists the Out chooser's sections, Output, Bus and Main. What the rows cannot
// do is said under them, held, before anything is sent
// (SessionModel::newTracksProblem); a refusal on send keeps the dialog open.
// The rows stay for the session and reset when one opens. The output column
// feeds the row to a device output, an aux input the session has, a new one,
// or the Main.
import QtQuick
import Sonora

Rectangle {
    id: dlg
    required property ShellModel shell
    required property SessionModel session
    // The inputs the picker lists; null leaves the column read-only.
    property IoSetupModel io: null
    readonly property var freshRow: ({ count: "1", stereo: false, aux: false, output: "master", name: "", input: -1 })
    property var rows: [freshRow]
    property bool assign: true
    // Read when the dialog opens, since the device and the buses may change.
    property int capture: 0
    property int freeInputs: 0
    property var outputs: []

    readonly property int cCount: 48
    readonly property int cWidth: 104
    readonly property int cType: 112
    readonly property int cInput: 92
    readonly property int cOutput: 120
    readonly property int cName: 116
    readonly property int cRemove: 28
    readonly property int gap: Theme.space2
    readonly property int gridWidth: cCount + cWidth + cType + cInput + cOutput + cName + cRemove + 6 * gap

    readonly property string spec: {
        const clean = t => t.replace(/[:;,]/g, " ").trim()
        const r = rows.map(x => x.count.trim() + ":" + (x.aux || x.stereo ? "stereo" : "mono")
                                + ":" + (x.aux ? "aux" : "audio") + ":"
                                + x.output + ":" + clean(x.name)
                                + ":" + ((x.input ?? -1) < 0 ? "auto" : "i" + x.input))
        return r.join(",") + ";;" + (assign ? "1" : "0")
    }
    readonly property string problem: session.newTracksProblem(spec)
    readonly property var inputTexts: problem.length === 0 ? session.newTracksInputs(spec) : []
    readonly property bool hasAux: rows.some(x => x.aux)
    // Channels the audio rows need against the free inputs of the device.
    readonly property int needed: {
        let n = 0
        for (const x of rows) if (!x.aux) n += (parseInt(x.count) || 0) * (x.stereo ? 2 : 1)
        return n
    }

    visible: false
    width: gridWidth + 2 * Theme.space4
    height: column.implicitHeight + 2 * Theme.space4
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    MouseArea { anchors.fill: parent }

    function show() {
        capture = session.captureChannels()
        freeInputs = session.freeInputCount()
        // The Master is the Main in the operator's words (Output, Bus, Aux and Main stay distinct).
        // The Out chooser's order and sections: Output, Bus, Main.
        const all = session.newTracksOutputs()
        const hw = all.filter(o => o.token[0] === "h").map(o => ({ label: o.label, token: o.token, section: "output" }))
        const bus = all.filter(o => o.token[0] === "b").map(o => ({ label: o.label, token: o.token, section: "bus" }))
        outputs = hw.concat(bus).concat([{ label: "New Aux…", token: "new", section: "bus" },
                                         { label: "Main", token: "master", section: "main" }])
        // An output that went away since is back on the Master.
        rows = rows.map(x => outputs.some(o => o.token === x.output)
                            ? x : Object.assign({}, x, { output: "master" }))
        visible = true
        rowRepeater.itemAt(0).focusCount()
        // The field may already hold focus from the last time, so no change
        // of focus says the keys are the dialog's again.
        shell.setTextEntry(true)
    }
    function close() {
        visible = false
        shell.setTextEntry(false)
    }
    function accept() {
        if (problem.length > 0) return
        if (shell.invokeWith("track.new", -1, spec)) close()
    }
    function addRow() {
        const last = rows[rows.length - 1]
        // A picked input is not copied: two rows on one input is rarely meant.
        rows = rows.concat([Object.assign({}, last, { name: "", input: -1 })])
    }
    function removeRow(i) {
        if (rows.length < 2) return
        const r = rows.slice()
        r.splice(i, 1)
        rows = r
    }
    function setRow(i, key, value) {
        const r = rows.slice()
        r[i] = Object.assign({}, r[i])
        r[i][key] = value
        rows = r
    }
    function perInput() {
        rows = [Object.assign({}, freshRow, { count: String(freeInputs) })]
        assign = true
    }
    // The Out list, the same entries as the strips' chooser (SendModel): it
    // scrolls, since a device with 20 outputs lists 30 and more.
    property int listRow: -1
    property real listX: 0
    property real listY: 0
    function openOutputList(row, field) {
        const p = dlg.mapFromItem(field, 0, field.height)
        listX = p.x
        listY = p.y
        listRow = row
    }
    // + and - on a field that is not a name: a row more, this row less.
    function rowKey(event, i) {
        // The rows are rebuilt, so the keys go to the count of the row now in reach.
        if (event.key === Qt.Key_Plus) {
            addRow()
            rowRepeater.itemAt(rows.length - 1).focusCount()
            event.accepted = true
        } else if (event.key === Qt.Key_Minus) {
            removeRow(i)
            rowRepeater.itemAt(Math.min(i, rows.length - 1)).focusCount()
            event.accepted = true
        }
    }
    function openInputs(row, field) {
        if (inputPickerLoader.item === null || rows[row].aux) return
        const x = rows[row]
        inputPickerLoader.pickRow = row
        inputPickerLoader.item.openFor(field, x.stereo ? 2 : 1, x.input ?? -1,
                                       "Row " + (row + 1) + (x.stereo ? " records pairs from" : " records from"))
    }
    // The Input chooser of row `row`, as a click on its field opens it.
    function openInputsAt(row) { rowRepeater.itemAt(row)?.openInput() }
    function outputIndex(token) {
        for (let i = 0; i < outputs.length; ++i) if (outputs[i].token === token) return i
        return 0
    }
    Connections {
        target: dlg.session
        function onSessionOpened() {
            dlg.rows = [dlg.freshRow]
            dlg.assign = true
        }
    }

    component Label: Text {
        elide: Text.ElideRight
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    component Header: Label {
        height: 16
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    // A field that cycles through `items` on a click, Space or the arrows.
    component Choice: Rectangle {
        id: ch
        property var items: []
        property int current: 0
        property bool enabledField: true
        // A long list opens as a scrolling list instead of cycling.
        property bool dropdown: false
        signal picked(int index)
        signal openList()
        activeFocusOnTab: enabledField
        height: 28
        radius: Theme.radiusSmall
        color: Theme.window
        opacity: enabledField ? 1.0 : 0.45
        border.color: activeFocus ? Theme.accent : Theme.borderStrong
        function step(d) { if (enabledField && items.length > 0) picked((current + d + items.length) % items.length) }
        Text {
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: ch.items[ch.current] ?? ""
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        MouseArea {
            anchors.fill: parent
            onClicked: {
                ch.forceActiveFocus()
                if (ch.dropdown && ch.enabledField) ch.openList(); else ch.step(1)
            }
        }
        Keys.onSpacePressed: step(1)
        Keys.onRightPressed: step(1)
        Keys.onDownPressed: step(1)
        Keys.onLeftPressed: step(-1)
        Keys.onUpPressed: step(-1)
        Keys.onReturnPressed: dlg.accept()
        Keys.onEnterPressed: dlg.accept()
        Keys.onEscapePressed: dlg.close()
    }
    // Two sides, one lit: Mono | Stereo.
    component Segmented: Rectangle {
        id: seg
        property var items: []
        property int current: 0
        property bool enabledField: true
        signal picked(int index)
        activeFocusOnTab: enabledField
        height: 28
        radius: Theme.radiusSmall
        color: Theme.window
        opacity: enabledField ? 1.0 : 0.45
        border.color: activeFocus ? Theme.accent : Theme.borderStrong
        Row {
            anchors.fill: parent
            Repeater {
                model: seg.items.length
                Rectangle {
                    required property int index
                    width: seg.width / seg.items.length
                    height: seg.height
                    radius: Theme.radiusSmall
                    color: seg.current === index ? Theme.accent : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: seg.items[index]
                        color: seg.current === index ? Theme.textOnAccent : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { seg.forceActiveFocus(); if (seg.enabledField) seg.picked(index) }
                    }
                }
            }
        }
        function step(d) {
            if (enabledField) picked(Math.max(0, Math.min(items.length - 1, current + d)))
        }
        Keys.onSpacePressed: step(current === 0 ? 1 : -1)
        Keys.onRightPressed: step(1)
        Keys.onLeftPressed: step(-1)
        Keys.onReturnPressed: dlg.accept()
        Keys.onEnterPressed: dlg.accept()
        Keys.onEscapePressed: dlg.close()
    }
    component Field: Rectangle {
        id: fld
        property alias text: input.text
        property alias input: input
        signal edited(string text)
        height: 28
        radius: Theme.radiusSmall
        color: Theme.window
        border.color: input.activeFocus ? Theme.accent : Theme.borderStrong
        TextInput {
            id: input
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            selectionColor: Theme.selectionFill
            selectedTextColor: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
            // The keys stay the dialog's while it is open, on the choices too:
            // only close() hands them back to the key map.
            onActiveFocusChanged: { dlg.shell.setTextEntry(activeFocus || dlg.visible); if (activeFocus) selectAll() }
            onTextEdited: fld.edited(text)
            Keys.onEscapePressed: dlg.close()
            Keys.onReturnPressed: dlg.accept()
            Keys.onEnterPressed: dlg.accept()
        }
    }
    component RoundButton: Rectangle {
        id: rb
        property string glyph
        property bool available: true
        signal clicked()
        width: 28
        height: 28
        radius: 14
        color: area.containsMouse && available ? Theme.hover : Theme.raised
        border.color: Theme.borderSubtle
        opacity: available ? 1.0 : 0.35
        Text {
            anchors.centerIn: parent
            text: rb.glyph
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            onClicked: if (rb.available) rb.clicked()
        }
    }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
        spacing: Theme.space2

        Text {
            text: "New Tracks"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
        }
        Row {
            spacing: dlg.gap
            Header { width: dlg.cCount; text: "Count" }
            Header { width: dlg.cWidth; text: "Width" }
            Header { width: dlg.cType; text: "Type" }
            Header { width: dlg.cInput; text: "Input" }
            Header { width: dlg.cOutput; text: "Output" }
            Header { width: dlg.cName; text: "Name" }
        }
        Repeater {
            id: rowRepeater
            model: dlg.rows.length
            Row {
                id: line
                required property int index
                readonly property var rowSpec: dlg.rows[index]
                function focusCount() { countField.input.forceActiveFocus() }
                function focusInput() { inputField.forceActiveFocus() }
                function openInput() { dlg.openInputs(index, inputField) }
                spacing: dlg.gap
                Field {
                    id: countField
                    objectName: "newTracksCount" + line.index
                    width: dlg.cCount
                    text: line.rowSpec.count
                    onEdited: t => dlg.setRow(line.index, "count", t)
                    input.horizontalAlignment: TextInput.AlignRight
                    input.Keys.onPressed: e => dlg.rowKey(e, line.index)
                }
                Segmented {
                    objectName: "newTracksWidth" + line.index
                    width: dlg.cWidth
                    items: ["Mono", "Stereo"]
                    current: line.rowSpec.aux || line.rowSpec.stereo ? 1 : 0
                    enabledField: !line.rowSpec.aux
                    onPicked: i => dlg.setRow(line.index, "stereo", i === 1)
                    Keys.onPressed: e => dlg.rowKey(e, line.index)
                }
                Choice {
                    objectName: "newTracksType" + line.index
                    width: dlg.cType
                    items: ["Audio Track", "Aux Input"]
                    current: line.rowSpec.aux ? 1 : 0
                    onPicked: i => dlg.setRow(line.index, "aux", i === 1)
                    Keys.onPressed: e => dlg.rowKey(e, line.index)
                }
                Rectangle {
                    id: inputField
                    objectName: "newTracksInput" + line.index
                    readonly property bool auto: (line.rowSpec.input ?? -1) < 0
                    readonly property bool pickable: dlg.io !== null && !line.rowSpec.aux
                    readonly property string text: dlg.inputTexts[line.index] ?? "-"
                    width: dlg.cInput
                    height: 28
                    radius: Theme.radiusSmall
                    activeFocusOnTab: pickable
                    color: Theme.window
                    opacity: line.rowSpec.aux ? 0.45 : 1.0
                    border.color: activeFocus ? Theme.accent : Theme.borderStrong
                    Text {
                        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: 14 }
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        text: inputField.text
                        // Auto reads lighter and slanted, a pick reads as set.
                        color: inputField.auto && !line.rowSpec.aux ? Theme.textSecondary : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody; italic: inputField.auto && !line.rowSpec.aux; features: { "tnum": 1 } }
                    }
                    Text {
                        anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                        visible: inputField.pickable
                        text: "▾"
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { inputField.forceActiveFocus(); dlg.openInputs(line.index, inputField) }
                    }
                    Keys.onSpacePressed: dlg.openInputs(line.index, inputField)
                    Keys.onDownPressed: dlg.openInputs(line.index, inputField)
                    Keys.onReturnPressed: dlg.accept()
                    Keys.onEnterPressed: dlg.accept()
                    Keys.onEscapePressed: dlg.close()
                    Keys.onPressed: e => dlg.rowKey(e, line.index)
                }
                Choice {
                    objectName: "newTracksOutput" + line.index
                    width: dlg.cOutput
                    items: dlg.outputs.map(o => o.label)
                    current: dlg.outputIndex(line.rowSpec.output)
                    dropdown: true
                    onOpenList: dlg.openOutputList(line.index, this)
                    onPicked: i => dlg.setRow(line.index, "output", dlg.outputs[i].token)
                    Keys.onPressed: e => dlg.rowKey(e, line.index)
                }
                Field {
                    objectName: "newTracksName" + line.index
                    width: dlg.cName
                    text: line.rowSpec.name
                    onEdited: t => dlg.setRow(line.index, "name", t)
                    Text {
                        anchors { fill: parent; leftMargin: Theme.space2 }
                        verticalAlignment: Text.AlignVCenter
                        visible: parent.text.length === 0
                        text: "Track name"
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                }
                RoundButton {
                    objectName: "newTracksRemove" + line.index
                    glyph: "−"
                    available: dlg.rows.length > 1
                    onClicked: dlg.removeRow(line.index)
                }
            }
        }
        Item {
            width: dlg.gridWidth
            height: 28
            RoundButton {
                objectName: "newTracksAdd"
                anchors.right: parent.right
                glyph: "+"
                onClicked: dlg.addRow()
            }
            Label {
                anchors { left: parent.left; right: parent.right; rightMargin: 34; verticalCenter: parent.verticalCenter }
                objectName: "newTracksWhy"
                text: dlg.hasAux ? "Aux Inputs are always stereo; their input is their own bus: send tracks to it with Output."
                                 : "The session has one Master."
            }
        }
        Row {
            spacing: dlg.gap
            Choice {
                objectName: "newTracksAssign"
                width: 56
                items: ["On", "Off"]
                current: dlg.assign ? 0 : 1
                onPicked: i => { dlg.assign = i === 0 }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: dlg.gridWidth - 56 - dlg.gap
                objectName: "newTracksAssignLabel"
                text: "Assign inputs automatically: the next free capture channels; a stereo track takes a pair"
            }
        }
        Label {
            objectName: "newTracksProblem"
            visible: dlg.problem.length > 0
            width: dlg.gridWidth
            text: "! " + dlg.problem
            color: Theme.caution
        }
        Label {
            objectName: "newTracksShort"
            visible: dlg.problem.length === 0 && dlg.assign && dlg.capture > 0 && dlg.needed > dlg.freeInputs
            width: dlg.gridWidth
            text: "! " + dlg.freeInputs + " free input" + (dlg.freeInputs === 1 ? "" : "s") + ", these need "
                  + dlg.needed + ": the rest sit on inputs the device lacks."
            color: Theme.caution
        }
        Row {
            spacing: dlg.gap
            anchors.right: parent.right
            SButton {
                objectName: "newTracksPerInput"
                // Hidden when the engine has not said how many inputs the device has.
                visible: dlg.capture > 0 && dlg.freeInputs > 0
                text: "One mono track per input"
                implicitHeight: 28
                onClicked: dlg.perInput()
            }
            SButton {
                objectName: "newTracksCancel"
                text: "Cancel"
                implicitHeight: 28
                onClicked: dlg.close()
            }
            SButton {
                objectName: "newTracksCreate"
                primary: true
                text: "Create"
                implicitHeight: 28
                available: dlg.problem.length === 0
                active: true
                onClicked: dlg.accept()
            }
        }
    }

    Rectangle {
        id: outputList
        objectName: "newTracksOutputList"
        visible: dlg.listRow >= 0
        z: 10
        x: Math.min(dlg.listX, dlg.width - width)
        y: dlg.listY
        width: dlg.cOutput + 40
        height: Math.min(320, outputView.contentHeight + 2)
        radius: Theme.radiusSmall
        color: Theme.panel
        border.color: Theme.borderStrong
        focus: visible
        Keys.onEscapePressed: dlg.listRow = -1
        ListView {
            id: outputView
            anchors { fill: parent; margins: 1 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: dlg.outputs
            delegate: Rectangle {
                required property var modelData
                required property int index
                objectName: "newTracksOutputChoice" + index
                width: outputView.width
                readonly property bool headed: index === 0 || dlg.outputs[index - 1].section !== modelData.section
                height: headed ? 40 : 22
                color: "transparent"
                Text {
                    objectName: "newTracksOutputSection" + modelData.section
                    visible: parent.headed
                    x: Theme.space2; y: 4
                    text: modelData.section === "output" ? "OUTPUT" : modelData.section === "bus" ? "BUS" : "MAIN"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                }
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    height: 22
                    color: area.containsMouse ? Theme.hover : "transparent"
                }
                Text {
                    anchors { fill: parent; topMargin: parent.headed ? 18 : 0; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: modelData.label
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                MouseArea {
                    id: area
                    anchors { fill: parent; topMargin: parent.headed ? 18 : 0 }
                    hoverEnabled: true
                    onClicked: {
                        dlg.setRow(dlg.listRow, "output", modelData.token)
                        dlg.listRow = -1
                    }
                }
            }
        }
    }

    // The shared input list, over the whole window so it is never clipped.
    Loader {
        id: inputPickerLoader
        property int pickRow: -1
        parent: dlg.parent
        anchors.fill: parent
        z: dlg.z + 1
        active: dlg.io !== null
        sourceComponent: InputPicker {
            objectName: "newTracksInputPicker"
            io: dlg.io
            onInputPicked: input => {
                dlg.setRow(inputPickerLoader.pickRow, "input", input)
                rowRepeater.itemAt(inputPickerLoader.pickRow)?.focusInput()
            }
        }
    }
}
