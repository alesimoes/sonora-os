// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track menu (ADR-0023), on the selected tracks: each item sends the
// command its key sends, and the ones that can act on several tracks do (one
// rule, track_selection_targets.h). The first line says how many. "Process Selection With" asks the host to open its
// insert list (processWithRequested).
import QtQuick
import Sonora

Rectangle {
    id: menu
    objectName: "trackMenu"
    required property ShellModel shell
    required property SessionModel session
    // The window the menu is kept inside of; the host sets them.
    property real hostWidth: 0
    property real hostHeight: 0
    signal processWithRequested(real x, real y)
    // "Monitor loudness": AS-LOUDNESS on this track (ADR-0354); the host opens it.
    signal monitorLoudnessRequested(int track)
    visible: false
    z: 10
    // The track whose name was right-clicked: the reference state of Mute, Solo
    // and Record Arm (every selected track is set to the opposite of its state).
    // -1 from the toolbar button: the first selected track is the reference.
    property int clickedTrack: -1
    function show(px, py) { showOn(px, py, -1) }
    function showOn(px, py, track) {
        clickedTrack = track
        x = Math.min(px, hostWidth - width - Theme.space2)
        y = Math.min(py + Theme.space1, hostHeight - height - Theme.space2)
        visible = true
    }
    readonly property int reference: clickedTrack >= 0 && session.selectedTracks.indexOf(clickedTrack) >= 0
                                     ? clickedTrack : session.selectedTrack
    width: 220
    height: trackColumn.implicitHeight + 2 * Theme.space1
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    MouseArea { anchors.fill: parent }

    Column {
        id: trackColumn
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
        spacing: 2
        Repeater {
            model: {
                const sel = session.selectedTrack
                const n = session.trackCount
                const frozen = session.selectedTrackFrozen
                const render = shell.renderAvailable && !shell.renderRunning
                // ADR-0279: offered only by an engine announcing track.stereo_combine;
                // reading the selection too, since the fold follows it.
                const nSel = session.selectedTracks.length
                const multi = nSel > 1
                const one = !multi
                const fold = nSel > 0 ? session.stereoFold : ""
                const foldItems = !shell.stereoCombineAvailable ? [] : [
                    { name: "trackCombineStereo", label: "Combine to Stereo", command: "track.combine_stereo", fold: "combine", on: fold === "combine" },
                    { name: "trackSplitMono", label: "Split to Mono", command: "track.split_mono", fold: "split", on: fold === "split" }
                ]
                // Dependency on the group tags: the entries follow a group made or switched off.
                const tagged = session.trackGroupTags.length
                // A track in a group that is on can be changed alone, as Ctrl+Shift does on a strip.
                const aloneItems = sel >= 0 && tagged >= 0 && session.inActiveGroup(menu.reference) ? [
                    { name: "trackMuteAlone", label: "Mute This Track Only", command: "track.toggle_mute", alone: "mute", reference: true, on: true },
                    { name: "trackSoloAlone", label: "Solo This Track Only", command: "track.toggle_solo", alone: "solo", reference: true, on: true },
                    { name: "trackArmAlone", label: "Record Arm This Track Only", command: "track.toggle_arm", alone: "arm", reference: true, on: true }
                ] : []
                const names = session.trackNames
                const header = multi ? nSel + " tracks selected"
                                     : (sel >= 0 && sel < names.length ? names[sel] : "No track selected")
                const hidden = typeof trackViews !== "undefined" && trackViews !== null ? trackViews.hiddenCount : 0
                const bounceOn = sel >= 0 && shell.bounceSourceAvailable
                const notes = (multi ? [{ name: "trackMultiNote", note: true, label: "Rename, Move, Freeze, Commit and Process work on one track at a time.", command: "", on: false }] : [])
                    .concat(sel >= 0 && !shell.bounceSourceAvailable
                            ? [{ name: "trackBounceNote", note: true, label: "This engine bounces the mix only.", command: "", on: false }] : [])
                return [
                    { name: "trackMenuHeader", note: true, compact: true, label: header, command: "", on: false },
                    { name: "trackNew", label: "New…", command: "track.new", on: true },
                    { name: "trackDuplicate", label: "Duplicate", command: "track.duplicate", on: sel >= 0 },
                ].concat(foldItems, [
                    { name: "trackDelete", label: "Delete", command: "track.delete", on: sel >= 0 },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackRename", label: "Rename…", command: "track.rename", needsOne: true, on: sel >= 0 && one },
                    { name: "trackColourItem", label: "Colour…", command: "track.colour", on: sel >= 0 },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackGroup", label: "Group…", command: "group.new", on: multi },
                    { name: "trackHide", label: "Hide", command: "track.hide", on: sel >= 0 },
                    { name: "trackShowAll", label: "Show All Tracks", command: "track.show_all", on: hidden > 0 },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackMute", label: "Mute", command: "track.toggle_mute", reference: true, on: sel >= 0 },
                    { name: "trackSolo", label: "Solo", command: "track.toggle_solo", reference: true, on: sel >= 0 },
                    { name: "trackArm", label: "Record Arm", command: "track.toggle_arm", arm: true, reference: true, on: sel >= 0 },
                    ...aloneItems,
                    { name: "", label: "", command: "", on: false },
                    { name: "trackMoveUp", label: "Move Up", command: "track.move_up", needsOne: true, on: sel > 0 && one },
                    { name: "trackMoveDown", label: "Move Down", command: "track.move_down", needsOne: true, on: sel >= 0 && sel < n - 1 && one },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackMonitorLoudness", label: "Monitor loudness", command: "", monitor: true, needsOne: true, on: sel >= 0 && one },
                    { name: "trackBounceTracks", label: "Bounce Tracks…", command: "window.bounce", argument: "tracks", on: bounceOn },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackFreeze", label: "Freeze", command: "track.freeze", render: "freeze", needsOne: true, on: render && sel >= 0 && !frozen && one },
                    { name: "trackCommit", label: "Commit", command: "track.commit", render: "commit", needsOne: true, on: render && sel >= 0 && !frozen && one },
                    { name: "trackUnfreeze", label: "Unfreeze", command: "track.unfreeze", render: "unfreeze", needsOne: true, on: render && frozen && one },
                    { name: "trackProcess", label: "Process Selection", command: "track.process_selection", render: "process", needsOne: true, on: render && sel >= 0 && !frozen && one },
                    // ADR-0087: one chosen insert, offered only by an engine that renders it.
                    { name: "trackProcessWith", label: "Process Selection With ▸", command: "track.process_selection", render: "with", needsOne: true,
                      on: render && shell.renderInsertAvailable && sel >= 0 && !frozen && session.rangeOnSelectedTrack && one }
                ], notes)
            }
            Item {
                required property var modelData
                // An entry that does something: a command, or the host's own action.
                readonly property bool action: modelData.command.length > 0 || modelData.monitor === true
                width: trackColumn.width
                height: action ? 26 : (modelData.note === true ? (modelData.compact === true ? 24 : 40) : 7)
                Text {
                    visible: modelData.note === true
                    // Only a note carries the name: the entry's own button has it otherwise.
                    objectName: modelData.note === true ? modelData.name : ""
                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    text: modelData.label
                    wrapMode: Text.WordWrap
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    verticalAlignment: Text.AlignVCenter
                    color: Theme.textSecondary
                    font.pixelSize: Theme.textSmall
                }
                Rectangle {
                    visible: !parent.action && modelData.note !== true
                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                    height: 1
                    color: Theme.borderSubtle
                }
                SButton {
                    objectName: modelData.name
                    visible: parent.action
                    anchors.fill: parent
                    bold: false
                    fontPx: Theme.textBody
                    available: modelData.on
                    text: modelData.label
                    onClicked: {
                        // Dimmed for the count or the engine: a click says nothing.
                        if (!modelData.on && modelData.monitor === true) return
                        if (!modelData.on && (modelData.needsOne === true || modelData.name === "trackBounceTracks")) return
                        if (modelData.render === "with") {
                            menu.processWithRequested(menu.x + menu.width, menu.y + parent.y)
                            return
                        }
                        menu.visible = false
                        if (modelData.monitor === true) { menu.monitorLoudnessRequested(menu.reference); return }
                        if (modelData.fold) { session.foldStereo(modelData.fold); return }
                        if (modelData.alone === "arm") {
                            shell.armClick(menu.reference, Qt.ControlModifier | Qt.ShiftModifier, [])
                            return
                        }
                        if (modelData.alone) { session.toggleAlone(modelData.alone, menu.reference); return }
                        // A render names the track and its range from the selection.
                        if (modelData.render) session.renderInPlace(modelData.render)
                        else if (modelData.argument) shell.invokeWith(modelData.command, -1, modelData.argument)
                        // Every selected track takes the opposite of the clicked one's state.
                        else if (modelData.arm && session.selectedTracks.length > 1)
                            shell.armClick(menu.reference, Qt.ShiftModifier, session.selectedTracks)
                        else shell.invoke(modelData.command, modelData.reference === true ? menu.reference : -1)
                    }
                }
            }
        }
    }
}
