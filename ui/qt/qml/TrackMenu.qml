// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track menu (ADR-0023), on the selected track: each item sends the
// command its key sends. "Process Selection With" asks the host to open its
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
    visible: false
    z: 10
    function show(px, py) {
        x = Math.min(px, hostWidth - width - Theme.space2)
        y = Math.min(py + Theme.space1, hostHeight - height - Theme.space2)
        visible = true
    }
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
                const fold = nSel > 0 ? session.stereoFold : ""
                const foldItems = !shell.stereoCombineAvailable ? [] : [
                    { name: "trackCombineStereo", label: "Combine to Stereo", command: "track.combine_stereo", fold: "combine", on: fold === "combine" },
                    { name: "trackSplitMono", label: "Split to Mono", command: "track.split_mono", fold: "split", on: fold === "split" }
                ]
                return [
                    { name: "trackNew", label: "New…", command: "track.new", on: true },
                    { name: "trackDuplicate", label: "Duplicate", command: "track.duplicate", on: sel >= 0 },
                ].concat(foldItems, [
                    { name: "trackDelete", label: "Delete", command: "track.delete", on: sel >= 0 },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackRename", label: "Rename…", command: "track.rename", on: sel >= 0 },
                    { name: "trackColourItem", label: "Colour…", command: "track.colour", on: sel >= 0 },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackGroup", label: "Group…", command: "group.new", on: session.selectedTracks.length > 1 },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackMoveUp", label: "Move Up", command: "track.move_up", on: sel > 0 },
                    { name: "trackMoveDown", label: "Move Down", command: "track.move_down", on: sel >= 0 && sel < n - 1 },
                    { name: "", label: "", command: "", on: false },
                    { name: "trackFreeze", label: "Freeze", command: "track.freeze", render: "freeze", on: render && sel >= 0 && !frozen },
                    { name: "trackCommit", label: "Commit", command: "track.commit", render: "commit", on: render && sel >= 0 && !frozen },
                    { name: "trackUnfreeze", label: "Unfreeze", command: "track.unfreeze", render: "unfreeze", on: render && frozen },
                    { name: "trackProcess", label: "Process Selection", command: "track.process_selection", render: "process", on: render && sel >= 0 && !frozen },
                    // ADR-0087: one chosen insert, offered only by an engine that renders it.
                    { name: "trackProcessWith", label: "Process Selection With ▸", command: "track.process_selection", render: "with",
                      on: render && shell.renderInsertAvailable && sel >= 0 && !frozen && session.rangeOnSelectedTrack }
                ])
            }
            Item {
                required property var modelData
                width: trackColumn.width
                height: modelData.command.length > 0 ? 26 : (modelData.note === true ? 40 : 7)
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
                    visible: modelData.command.length === 0 && modelData.note !== true
                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                    height: 1
                    color: Theme.borderSubtle
                }
                SButton {
                    objectName: modelData.name
                    visible: modelData.command.length > 0
                    anchors.fill: parent
                    bold: false
                    fontPx: Theme.textBody
                    available: modelData.on
                    text: modelData.label
                    onClicked: {
                        if (modelData.render === "with") {
                            menu.processWithRequested(menu.x + menu.width, menu.y + parent.y)
                            return
                        }
                        menu.visible = false
                        if (modelData.fold) { session.foldStereo(modelData.fold); return }
                        // A render names the track and its range from the selection.
                        if (modelData.render) session.renderInPlace(modelData.render)
                        else shell.invoke(modelData.command, -1)
                    }
                }
            }
        }
    }
}
