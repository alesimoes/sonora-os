// SPDX-License-Identifier: GPL-3.0-or-later
//
// The presets of the plug-in the insert panel shows (ADR-0393): the name of
// the one it stands at, which opens the menu (the defaults, the factory ones
// by instrument, the user's), Save with a name typed in place, and Delete for
// a preset of the user's. Loading is one undo step. A refusal stays written
// under the bar until the next action, because a preset that was not saved
// must not look saved.
import QtQuick
import Sonora

Item {
    id: bar
    property var inserts: null
    property var shell: null
    // What the menu covers: the panel.
    property Item popupParent: null
    readonly property var info: inserts !== null ? inserts.panelPresets : ({})
    readonly property bool menuOpen: menu.visible
    property bool naming: false
    // The name typed is taken: Save asks to replace it.
    property bool replacing: false
    property bool deleteArmed: false
    property string message

    function reset() {
        naming = false
        replacing = false
        deleteArmed = false
        message = ""
        menu.close()
    }
    function save() {
        const r = inserts.savePreset(nameInput.text, replacing)
        if (r.ok) { reset(); return }
        replacing = r.taken
        message = "Not saved: " + r.why
    }

    objectName: "presetBar"
    visible: info.available === true
    height: visible ? column.implicitHeight : 0
    onVisibleChanged: reset()
    Connections {
        target: bar.inserts
        // Another insert, or this one closed: nothing half done carries over.
        function onPanelInsertChanged() { bar.reset() }
    }

    Column {
        id: column
        width: parent.width
        spacing: Theme.space1

        Row {
            spacing: Theme.space1
            SButton {
                id: menuButton
                objectName: "presetMenuButton"
                width: Math.max(120, Math.min(240, bar.width - saveButton.width - deleteButton.width - 2 * Theme.space1))
                text: (bar.info.label ?? "Presets") + "  \u25BE"
                alignLeft: true
                tip: "Choose a preset (loading one can be undone)"
                implicitHeight: 22
                onClicked: {
                    bar.reset()
                    bar.inserts.reloadPresets()
                    const p = mapToItem(menu.parent, 0, height)
                    menu.show(p.x, p.y)
                }
            }
            SButton {
                id: saveButton
                objectName: "presetSave"
                text: "Save"
                tip: "Save these settings as a preset of yours"
                implicitHeight: 22
                active: bar.naming
                onClicked: {
                    const open = !bar.naming
                    bar.reset()
                    bar.naming = open
                    if (!open) return
                    nameInput.text = bar.info.userName ?? ""
                    nameInput.forceActiveFocus()
                    nameInput.selectAll()
                }
            }
            SButton {
                id: deleteButton
                objectName: "presetDelete"
                // Dimmed, not hidden: the bar does not jump as presets change.
                available: (bar.info.userId ?? "") !== ""
                text: bar.deleteArmed ? "Delete? Click again" : "Delete"
                tip: available ? "Delete this preset of yours; the plug-in's settings stay"
                               : "Only your own presets can be deleted"
                implicitHeight: 22
                active: bar.deleteArmed
                activeColour: Theme.alarm
                onClicked: {
                    if (!available) return
                    if (!bar.deleteArmed) { bar.reset(); bar.deleteArmed = true; return }
                    const why = bar.inserts.deletePreset(bar.info.userId)
                    bar.reset()
                    if (why !== "") bar.message = "Not deleted: " + why
                }
            }
        }

        Row {
            visible: bar.naming
            height: visible ? implicitHeight : 0
            spacing: Theme.space1
            Rectangle {
                width: menuButton.width; height: 22
                radius: Theme.radius
                color: Theme.sunken
                border.color: nameInput.activeFocus ? Theme.accent : Theme.borderSubtle
                TextInput {
                    id: nameInput
                    objectName: "presetName"
                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    maximumLength: 64
                    color: Theme.text
                    selectionColor: Theme.selectionFill
                    selectedTextColor: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    onActiveFocusChanged: if (bar.shell !== null) bar.shell.setTextEntry(activeFocus)
                    // Another name is another question.
                    onTextEdited: { bar.replacing = false; bar.message = "" }
                    Keys.onReturnPressed: bar.save()
                    Keys.onEnterPressed: bar.save()
                    Keys.onEscapePressed: bar.reset()
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: nameInput.text.length === 0
                        text: "Name of the preset"
                        color: Theme.textTertiary
                        font: nameInput.font
                    }
                }
            }
            SButton {
                objectName: "presetSaveConfirm"
                text: bar.replacing ? "Replace" : "OK"
                tip: bar.replacing ? "Write over the preset of this name" : "Save under this name"
                implicitHeight: 22
                active: bar.replacing
                onClicked: bar.save()
            }
            SButton {
                objectName: "presetSaveCancel"
                text: "Cancel"
                implicitHeight: 22
                onClicked: bar.reset()
            }
        }

        Text {
            objectName: "presetMessage"
            visible: bar.message !== ""
            width: bar.width
            height: visible ? implicitHeight : 0
            wrapMode: Text.WordWrap
            text: bar.message
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    MenuPopup {
        id: menu
        parent: bar.popupParent !== null ? bar.popupParent : bar
        anchors.fill: parent
        shell: bar.shell
        panelName: "presetMenu"
        entries: bar.info.entries ?? []
        onChosen: (entry) => {
            menu.close()
            bar.inserts.loadPreset(entry.presetId)
        }
    }
}
