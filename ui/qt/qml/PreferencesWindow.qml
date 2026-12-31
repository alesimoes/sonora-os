// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Preferences: what the operator starts with on this machine
// (counter format, edit mode, grid), kept in a file of its own, apart from
// every session. The audio format and the folders are the engine's and the
// interface's to report, so they are shown, not offered; the record folder
// new sessions go to is one of the engine's settings below. The engine's own
// settings (ADR-0204) are offered only as the engine reports them: a value
// shown is the one it holds, a refused one keeps the old value and shows the
// engine's reason, and with no engine able to keep them the rows say so.
// A refusal stays in the window until the next choice.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property ShellModel shell
    required property SessionModel session
    property Item mover: win
    // The page in view: audio, session, display or editing. Audio is first
    // because the device is the choice an interface owner comes here for.
    property string tab: "audio"
    // The update check's model (ADR-0344); null in a scene without one.
    property var updates: null
    // Absent in a scene that does not provide it: the rows then do not show.
    readonly property var engineValues: typeof engineSettings !== "undefined" ? engineSettings : null
    readonly property var deviceValues: typeof audioDevices !== "undefined" ? audioDevices : null
    readonly property var outputValues: typeof audioOutput !== "undefined" ? audioOutput : null

    width: 440
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: session.preferencesOpen
    // Per-session state resets when it opens: always on Audio.
    onVisibleChanged: if (visible) tab = "audio"

    MouseArea { anchors.fill: parent }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    // A label and a read-only value.
    component Fact: Row {
        id: fact
        property string label
        property string value
        spacing: Theme.space2
        width: parent.width
        Text {
            width: 96
            text: fact.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            width: fact.width - 96 - Theme.space2
            text: fact.value
            elide: Text.ElideMiddle
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
    }

    // One button per choice; the one in force is lit.
    component Choice: Row {
        id: choice
        property string label
        property string what
        property var options: []
        property string current
        width: parent.width
        spacing: Theme.space1
        Text {
            width: 96
            anchors.verticalCenter: parent.verticalCenter
            text: choice.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        // Wraps: Nudge's eight values are wider than the 440 px window.
        Flow {
            width: choice.width - 96 - choice.spacing
            spacing: Theme.space1
            Repeater {
                model: choice.options
                SButton {
                    required property string modelData
                    objectName: "pref_" + choice.what + "_" + modelData
                    // on/off read like the other buttons; the stored value stays lowercase.
                    text: (modelData === "on" || modelData === "off") ? modelData.charAt(0).toUpperCase() + modelData.slice(1) : modelData
                    implicitWidth: 72; implicitHeight: 24
                    active: choice.current === modelData
                    onClicked: win.session.setPreference(choice.what, modelData)
                }
            }
        }
    }

    // A value the engine keeps: click it, type, Return sends the whole set.
    // Browsable: a Browse button beside the field emits browse().
    component EngineValue: Row {
        id: ev
        property string label
        property string what
        property string value
        property bool browsable: false
        // Held but not what the engine uses: shown in the caution colour.
        property bool caution: false
        signal browse()
        spacing: Theme.space2
        width: parent.width
        Text {
            width: 96
            anchors.verticalCenter: parent.verticalCenter
            text: ev.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        ValueField {
            id: evField
            objectName: "pref_engine_" + ev.what
            shell: win.shell
            width: ev.width - 96 - Theme.space2 - (browseButton.visible ? browseButton.width + Theme.space2 : 0)
            height: 22
            text: ev.value
            textColour: ev.caution ? Theme.caution : Theme.text
            editable: win.engineValues !== null && win.engineValues.reported
            onSubmitted: (typed) => {
                if (win.engineValues.set(ev.what, typed)) evField.finish()
            }
        }
        SButton {
            id: browseButton
            objectName: "pref_engine_" + ev.what + "_browse"
            visible: ev.browsable
            text: "Browse"; implicitWidth: 60; implicitHeight: 22
            onClicked: ev.browse()
        }
    }

    DialogColumn {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        room: win.mover.parent
        mover: win.mover

        head: [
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
                text: "Preferences"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "preferencesClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.shell.invoke("window.preferences", -1)
            }
        },
        Row {
            spacing: Theme.space1
            Repeater {
                model: [["audio", "Audio"], ["session", "Session"], ["display", "Display"], ["editing", "Editing"], ["assistant", "Assistant"], ["updates", "Updates"]]
                SButton {
                    required property var modelData
                    objectName: "prefTab_" + modelData[0]
                    text: modelData[1]; implicitWidth: 68; implicitHeight: 26   // 6 x 68 + gaps = 428
                    active: win.tab === modelData[0]
                    onClicked: { column.toTop(); win.tab = modelData[0] }
                }
            }
        }
        ]
        Column {
            objectName: "prefTab_audio_page"
            width: parent.width
            spacing: Theme.space2
            visible: win.tab === "audio"
            // Facts only: what the engine runs with now, a row appearing only
            // when its value exists. The buffer it is asked to use next is under
            // ENGINE SETTINGS (ADR-0204), the device under AUDIO DEVICE (ADR-0248).
            Overline { text: "PLAYBACK ENGINE (SET WHEN THE ENGINE STARTS)" }
            Fact {
                objectName: "prefAudio"; label: "Format"; value: win.shell.formatText
                visible: value.length > 0
            }
            Fact {
                objectName: "prefInputs"; label: "Inputs"; value: win.shell.trackCount + " tracks"
                visible: win.shell.trackCount > 0
            }

            // The device the engine records from (ADR-0248), from the engine's
            // own list; Apply moves the stream while the engine runs, Refresh
            // looks again for a card plugged in since. What is shown is what the
            // engine says it uses, and a refused Apply holds its reason here.
            Overline {
                text: "AUDIO DEVICE"
                visible: win.deviceValues !== null
            }
            Column {
                objectName: "prefAudioDevice"
                width: parent.width
                spacing: Theme.space1
                visible: win.deviceValues !== null
                Text {
                    objectName: "prefAudioDeviceState"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: !win.deviceValues ? ""
                          : (win.deviceValues.available || win.deviceValues.reported)
                            ? win.deviceValues.stateText
                            : "The engine owns the audio device and cannot change it from here. Set it where the engine is started, then restart the engine."
                    color: win.deviceValues && win.deviceValues.noDevice ? Theme.caution : Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall
                           weight: win.deviceValues && win.deviceValues.noDevice ? Font.DemiBold : Font.Normal }
                }
                Text {
                    objectName: "prefAudioDevicePrompt"
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: win.deviceValues !== null && win.deviceValues.needsChoice
                    text: "Pick the interface to record from, then Apply."
                    color: Theme.caution
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Repeater {
                    model: win.deviceValues ? win.deviceValues.devices : []
                    SButton {
                        required property string modelData
                        required property int index
                        objectName: "pref_device_" + index
                        width: parent.width
                        implicitHeight: 22
                        alignLeft: true
                        bold: index === win.deviceValues.currentIndex
                        text: modelData + (index === win.deviceValues.currentIndex ? "  - in use" : "")
                        active: index === win.deviceValues.selectedIndex
                        onClicked: win.deviceValues.choose(index)
                    }
                }
                Row {
                    spacing: Theme.space1
                    SButton {
                        objectName: "prefAudioDeviceRefresh"
                        text: "Refresh"; implicitWidth: 72; implicitHeight: 22
                        available: win.deviceValues !== null && win.deviceValues.available
                        onClicked: win.deviceValues.refresh()
                    }
                    SButton {
                        objectName: "prefAudioDeviceApply"
                        primary: true
                        text: "Apply"; implicitWidth: 72; implicitHeight: 22
                        available: win.deviceValues !== null && win.deviceValues.canApply
                        onClicked: win.deviceValues.apply()
                    }
                }
                Text {
                    objectName: "prefAudioDeviceRefusal"
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    text: win.deviceValues ? win.deviceValues.refusal : ""
                    color: Theme.alarm
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
            }

            PreferencesOutput {
                width: parent.width
                output: win.outputValues
                popupParent: win
            }

            // Device first, then the buffer it is asked to use at the next start
            // (ADR-0248); the format line above carries the sample rate in force.
            Overline {
                text: "BUFFER"
                visible: win.engineValues !== null && win.engineValues.reported
            }
            Column {
                objectName: "prefEngineBuffer"
                width: parent.width
                visible: win.engineValues !== null && win.engineValues.reported
                EngineValue {
                    label: "Buffer"; what: "buffer"
                    value: win.engineValues ? win.engineValues.buffer : ""
                }
            }
        }
        Column {
            objectName: "prefTab_session_page"
            width: parent.width
            spacing: Theme.space2
            visible: win.tab === "session"
            Overline { text: "CLICK / COUNT OFF (AT START)" }
            Choice {
                objectName: "prefClick"
                label: "Click"; what: "click"
                options: ["on", "off"]
                current: win.session.prefClick ? "on" : "off"
            }
            Choice {
                objectName: "prefCountOff"
                label: "Count off"; what: "countoff"
                options: ["on", "off"]
                current: win.session.prefCountOff ? "on" : "off"
            }

            // At launch (ADR-0303): back to the last session, as of its newer
            // autosave, with "Revert to saved" in the status bar.
            Overline { text: "AT LAUNCH" }
            Choice {
                objectName: "prefReopenLast"
                label: "Reopen last"; what: "reopenlast"
                options: ["on", "off"]
                current: win.session.prefReopenLast ? "on" : "off"
            }
            Choice {
                objectName: "prefRestoreAutosave"
                label: "Use autosave"; what: "restoreautosave"
                options: ["on", "off"]
                current: win.session.prefRestoreAutosave ? "on" : "off"
            }

            // The engine's settings (ADR-0204), as its last Report holds them.
            Overline {
                text: "ENGINE SETTINGS"
                visible: win.engineValues !== null
            }
            Column {
                objectName: "prefEngineSettings"
                width: parent.width
                spacing: Theme.space1
                visible: win.engineValues !== null && win.engineValues.reported
                EngineValue {
                    label: "Autosave every"; what: "autosave"
                    value: win.engineValues ? win.engineValues.autosave : ""
                }
                EngineValue {
                    objectName: "prefAutosaveKeep"
                    label: "Autosave copies kept"; what: "autosavekeep"
                    value: win.engineValues ? win.engineValues.autosaveKeep : ""
                }
                EngineValue {
                    label: "Backups kept"; what: "backups"
                    value: win.engineValues ? win.engineValues.backups : ""
                }
                EngineValue {
                    label: "AutoMatch time"; what: "automatch"
                    value: win.engineValues ? win.engineValues.automatch : ""
                }
                // Where new sessions record (protocol 76); the open one keeps
                // its folder, and the engine checks the folder before it takes it.
                EngineValue {
                    objectName: "prefRecordFolder"
                    label: "Record folder"; what: "recordfolder"
                    value: win.engineValues ? win.engineValues.recordFolder : ""
                    browsable: true
                    caution: win.engineValues ? !win.engineValues.recordFolderInUse : false
                    onBrowse: win.engineValues.browseRecordFolder()
                }
                FolderPickerPanel {
                    objectName: "prefRecordFolderPicker"
                    width: parent.width
                    picker: win.engineValues ? win.engineValues.recordFolderPicker : null
                    onChosen: (folder) => win.engineValues.set("recordfolder", folder)
                }
            }
            Overline { text: "RECORD PATHS" }
            Fact { objectName: "prefSessions"; label: "Sessions"; value: win.session.sessionsFolder() }
            Fact { objectName: "prefTemplates"; label: "Templates"; value: win.session.templatesFolder() }
            // The Loops panel reads this folder beside the session's own "loops"
            // folder and ~/Loops; empty names none. Return keeps it.
            Row {
                objectName: "prefLoopFolderRow"
                spacing: Theme.space2
                width: parent.width
                Text {
                    width: 96
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Loop folder"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                ValueField {
                    id: loopFolderField
                    objectName: "prefLoopFolder"
                    shell: win.shell
                    width: parent.width - 96 - Theme.space2
                    height: 22
                    text: win.session.prefLoopFolder
                    editable: true
                    onSubmitted: (typed) => {
                        if (win.session.setPreference("loopfolder", typed)) loopFolderField.finish()
                    }
                }
            }
        }
        Column {
            objectName: "prefTab_display_page"
            width: parent.width
            spacing: Theme.space2
            visible: win.tab === "display"
            Overline { text: "DISPLAY" }
            Choice {
                objectName: "prefCounter"
                label: "Main counter"; what: "counter"
                options: ["Bars|Beats", "Min:Secs", "Timecode", "Samples"]
                current: win.session.prefCounter
            }
        }
        Column {
            objectName: "prefTab_editing_page"
            width: parent.width
            spacing: Theme.space2
            visible: win.tab === "editing"
            Overline { text: "EDITING" }
            Choice {
                objectName: "prefMode"
                label: "Edit mode"; what: "mode"
                options: ["Shuffle", "Slip", "Spot", "Grid"]
                current: win.session.prefMode
            }
            Choice {
                objectName: "prefGrid"
                label: "Grid"; what: "grid"
                options: ["1 bar", "1/4", "1/8", "1/16"]
                current: win.session.prefGrid
            }
            Choice {
                objectName: "prefNudge"
                label: "Nudge"; what: "nudge"
                options: ["GRID", "BAR", "1/4", "1/8", "1/16", "100 ms", "10 ms", "1 ms"]
                current: win.session.prefNudge
            }
            Choice {
                objectName: "prefZoomAnchor"
                label: "Zoom anchors on"; what: "zoomanchor"
                options: ["Centre", "Selection or playhead"]
                current: win.session.prefZoomAnchor
            }
        }
        Loader {   // absent where the app does not provide the assistant (a scene, a test)
            objectName: "prefTab_assistant_page"; width: parent.width
            visible: win.tab === "assistant"; active: typeof assistantSettings !== "undefined"
            sourceComponent: AssistantPage { assistant: assistantSettings; shell: win.shell }
        }
        Loader {
            objectName: "prefTab_updates_page"; width: parent.width
            visible: win.tab === "updates"; active: win.updates !== null
            sourceComponent: PreferencesUpdates { updates: win.updates }
        }
        foot: [
        Text {
            objectName: "prefEnginePending"
            width: parent.width
            wrapMode: Text.Wrap
            text: win.engineValues ? win.engineValues.pendingText : ""
            visible: text.length > 0
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        },
        Text {
            objectName: "prefEngineRefusal"
            width: parent.width
            wrapMode: Text.Wrap
            text: !win.engineValues ? ""
                  : win.engineValues.refusal.length > 0 ? win.engineValues.refusal
                  : win.engineValues.reported ? ""
                  : "This engine reports no settings: they cannot be changed from here."
            visible: text.length > 0
            color: win.engineValues && win.engineValues.refusal.length > 0 ? Theme.alarm
                                                                                : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        },
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: "Kept in " + win.session.preferencesFile + ", for every session."
            visible: win.session.preferencesFile.length > 0
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        },
        Text {
            objectName: "prefRefusal"
            width: parent.width
            visible: text.length > 0
            wrapMode: Text.Wrap
            text: win.session.prefRefusal
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        ]
    }
}
