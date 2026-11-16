// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track > New... (ADR-0262): one row per kind of track, "count, mono or
// stereo, audio track or aux input", below the selected track in row order.
// Return creates, Esc cancels, Tab walks the fields; Space or the arrows
// change a choice. What the rows cannot do is said beside them, held, before
// anything is sent (SessionModel::newTracksProblem); a refusal on send keeps
// the dialog open. The rows stay for the session and reset when one opens.
import QtQuick
import Sonora

Rectangle {
    id: dlg
    required property ShellModel shell
    required property SessionModel session
    property var rows: [{ count: "1", stereo: false, aux: false }]
    property string prefix
    property bool assign: true
    // Read when the dialog opens, since the device may have changed.
    property int capture: 0
    property int freeInputs: 0
    readonly property string spec: {
        const r = rows.map(x => x.count.trim() + ":" + (x.aux || x.stereo ? "stereo" : "mono")
                                + ":" + (x.aux ? "aux" : "audio"))
        return r.join(",") + ";" + prefix.replace(/[;,]/g, " ") + ";" + (assign ? "1" : "0")
    }
    readonly property string problem: session.newTracksProblem(spec)
    readonly property bool hasAux: rows.some(x => x.aux)
    // Channels the audio rows need against the free inputs of the device.
    readonly property int needed: {
        let n = 0
        for (const x of rows) if (!x.aux) n += (parseInt(x.count) || 0) * (x.stereo ? 2 : 1)
        return n
    }

    visible: false
    width: 460
    height: column.implicitHeight + 2 * Theme.space4
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    MouseArea { anchors.fill: parent }

    function show() {
        capture = session.captureChannels()
        freeInputs = session.freeInputCount()
        visible = true
        rowRepeater.itemAt(0).focusCount()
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
        rows = rows.concat([{ count: last.count, stereo: last.stereo, aux: last.aux }])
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
        rows = [{ count: String(freeInputs), stereo: false, aux: false }]
        assign = true
    }
    Connections {
        target: dlg.session
        function onSessionOpened() {
            dlg.rows = [{ count: "1", stereo: false, aux: false }]
            dlg.prefix = ""
            dlg.assign = true
        }
    }

    component Label: Text {
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    // A field that cycles through `items` on a click, Space or the arrows.
    component Choice: Rectangle {
        id: ch
        property var items: []
        property int current: 0
        property bool enabledField: true
        signal picked(int index)
        activeFocusOnTab: enabledField
        height: 24
        radius: Theme.radiusSmall
        color: Theme.window
        opacity: enabledField ? 1.0 : 0.45
        border.color: activeFocus ? Theme.accent : Theme.borderStrong
        function step(d) { if (enabledField) picked((current + d + items.length) % items.length) }
        Text {
            anchors.centerIn: parent
            text: ch.items[ch.current]
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        MouseArea { anchors.fill: parent; onClicked: { ch.forceActiveFocus(); ch.step(1) } }
        Keys.onSpacePressed: step(1)
        Keys.onRightPressed: step(1)
        Keys.onDownPressed: step(1)
        Keys.onLeftPressed: step(-1)
        Keys.onUpPressed: step(-1)
        Keys.onReturnPressed: dlg.accept()
        Keys.onEnterPressed: dlg.accept()
        Keys.onEscapePressed: dlg.close()
    }
    component Field: Rectangle {
        id: fld
        property alias text: input.text
        property alias input: input
        signal edited(string text)
        height: 24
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
            onActiveFocusChanged: { dlg.shell.setTextEntry(activeFocus); if (activeFocus) selectAll() }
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
        width: 22
        height: 22
        radius: 11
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
        Repeater {
            id: rowRepeater
            model: dlg.rows.length
            Row {
                id: line
                required property int index
                readonly property var spec: dlg.rows[index]
                function focusCount() { countField.input.forceActiveFocus() }
                spacing: Theme.space2
                Field {
                    id: countField
                    objectName: "newTracksCount" + line.index
                    width: 52
                    text: line.spec.count
                    onEdited: t => dlg.setRow(line.index, "count", t)
                    input.horizontalAlignment: TextInput.AlignRight
                    KeyNavigation.tab: widthChoice
                }
                Choice {
                    id: widthChoice
                    objectName: "newTracksWidth" + line.index
                    width: 80
                    items: ["Mono", "Stereo"]
                    current: line.spec.aux || line.spec.stereo ? 1 : 0
                    enabledField: !line.spec.aux
                    onPicked: i => dlg.setRow(line.index, "stereo", i === 1)
                }
                Choice {
                    objectName: "newTracksType" + line.index
                    width: 140
                    items: ["Audio Track", "Aux Input"]
                    current: line.spec.aux ? 1 : 0
                    onPicked: i => dlg.setRow(line.index, "aux", i === 1)
                }
                RoundButton {
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "newTracksRemove" + line.index
                    glyph: "−"
                    available: dlg.rows.length > 1
                    onClicked: dlg.removeRow(line.index)
                }
                RoundButton {
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "newTracksAdd" + line.index
                    glyph: "+"
                    visible: line.index === dlg.rows.length - 1
                    onClicked: dlg.addRow()
                }
            }
        }
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: "Master Fader: the session has one Master."
        }
        Label {
            visible: dlg.hasAux
            width: parent.width
            wrapMode: Text.Wrap
            text: "Aux Inputs are buses: they go at the end of the aux order, not between tracks."
        }
        Row {
            spacing: Theme.space2
            Label { anchors.verticalCenter: parent.verticalCenter; text: "Name prefix"; width: 76 }
            Field {
                objectName: "newTracksPrefix"
                width: parent.width - 76 - Theme.space2
                text: dlg.prefix
                onEdited: t => { dlg.prefix = t }
            }
        }
        Row {
            spacing: Theme.space2
            Choice {
                objectName: "newTracksAssign"
                width: 56
                items: ["On", "Off"]
                current: dlg.assign ? 0 : 1
                onPicked: i => { dlg.assign = i === 0 }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: "Assign inputs: next free capture channels, a stereo track takes a pair"
            }
        }
        Label {
            objectName: "newTracksProblem"
            visible: dlg.problem.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: "! " + dlg.problem
            color: Theme.caution
        }
        Label {
            objectName: "newTracksShort"
            visible: dlg.problem.length === 0 && dlg.assign && dlg.capture > 0 && dlg.needed > dlg.freeInputs
            width: parent.width
            wrapMode: Text.Wrap
            text: "! The device has " + dlg.freeInputs + " free input" + (dlg.freeInputs === 1 ? "" : "s")
                  + " and these need " + dlg.needed + ": the rest are made on inputs it does not have."
            color: Theme.caution
        }
        Row {
            spacing: Theme.space2
            anchors.right: parent.right
            SButton {
                objectName: "newTracksPerInput"
                // Hidden when the engine has not said how many inputs the device has.
                visible: dlg.capture > 0 && dlg.freeInputs > 0
                text: "One mono track per input"
                implicitHeight: 24
                onClicked: dlg.perInput()
            }
            SButton {
                objectName: "newTracksCancel"
                text: "Cancel"
                implicitHeight: 24
                onClicked: dlg.close()
            }
            SButton {
                objectName: "newTracksCreate"
                text: "Create"
                implicitHeight: 24
                available: dlg.problem.length === 0
                active: true
                onClicked: dlg.accept()
            }
        }
    }
}
