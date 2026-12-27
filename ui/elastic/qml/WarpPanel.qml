// SPDX-License-Identifier: GPL-3.0-or-later
//
// Warp (ADR-0136): stretch the selected region by a ratio, along the warp
// markers placed on it, or to follow another track's take or the grid. Follow
// lists every hit that is off and by how much; only the ticked ones move, so
// nothing is snapped that the operator has not seen. Apply renders a
// stretched copy and the region plays it; the take is kept and one Undo goes
// back. Every action is a tempo.edit "elastic ..." text, the same words a key
// map or the Tempo dialog sends, so the panel adds no command of its own. A
// refusal stays inside the panel until the next try. On an engine built
// without the stretcher the controls are not shown at all, only why.
import QtQuick
import Sonora

Item {
    id: warpPanel
    property var shell: null
    // The session's WarpController; a picture sets the rest by hand instead.
    property var controller: null
    property bool available: controller ? controller.available : true
    property string unavailableReason: controller ? controller.unavailableReason : ""
    property string regionName: controller ? controller.regionName : ""
    property string regionLength: controller ? controller.regionLength : ""
    property var markers: controller ? controller.markers : []        // [{from, to, speed}]
    property string warpList: controller ? controller.warpList : ""   // "SRC:DST,..." for the words
    property var references: controller ? controller.references : []  // tracks, then the grid values
    property var proposals: controller ? controller.proposals : []    // [{at, offset, accepted, doubled}]
    property string summary: controller ? controller.summary : ""
    property int mode: 2             // 0 ratio, 1 markers, 2 follow
    property int algorithm: 0
    property string ratioText: "1.5"
    property string reference: ""
    property real tolerance: 10      // ms
    property real strength: 100
    property string problem: ""
    visible: false
    anchors.fill: parent
    z: 9

    readonly property var modes: ["Ratio", "Markers", "Follow"]
    readonly property var algorithms: [
        { label: "Polyphonic", word: "polyphonic", detail: "Full mixes, chords, pads" },
        { label: "Rhythmic", word: "rhythmic", detail: "Drums and loops: attacks stay sharp" },
        { label: "Monophonic", word: "monophonic", detail: "One voice or line: the formant is kept" },
        { label: "Varispeed", word: "varispeed", detail: "Tape speed: pitch follows the stretch" }
    ]

    function show() {
        problem = ""
        if (references.indexOf(reference) < 0) reference = references.length > 0 ? references[0] : ""
        visible = true
    }
    function close() {
        visible = false
        ratioInput.focus = false
        if (shell) shell.setTextEntry(false)
    }
    function words() {
        const algo = algorithms[algorithm].word
        if (mode === 0) return "elastic ratio " + ratioInput.text.trim() + " " + algo
        if (mode === 1) return warpList.length > 0 ? "elastic warp " + warpList + " " + algo : ""
        if (!controller) return ""
        const follow = controller.followList()
        problem = follow.problem
        return follow.words.length > 0 ? "elastic warp " + follow.words + " " + algo : ""
    }
    function findHits() {
        if (controller) problem = controller.findHits(reference, tolerance, Math.round(strength))
    }
    function apply() {
        problem = ""
        const text = words()
        if (text.length === 0) {
            if (problem.length === 0) problem = "place a warp marker first: a warp with none moves nothing"
            return
        }
        if (!shell) return
        if (shell.invokeWith("tempo.edit", -1, text)) {
            if (controller) controller.sent()
            close()
        } else problem = shell.statusText
    }

    MouseArea {
        anchors.fill: parent
        onClicked: warpPanel.close()
    }
    Rectangle {
        objectName: "warpPanel"
        z: 10
        anchors.centerIn: parent
        width: 460
        height: warpColumn.implicitHeight + 2 * Theme.space4
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            id: warpColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space3

            Row {
                width: parent.width
                spacing: Theme.space2
                Text {
                    id: warpTitle
                    text: "Warp"
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                }
                Text {
                    anchors.baseline: warpTitle.baseline
                    text: warpPanel.regionName.length > 0
                          ? warpPanel.regionName + (warpPanel.regionLength.length > 0 ? "  ·  " + warpPanel.regionLength : "")
                          : ""
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: warpPanel.available
                      ? "Renders a stretched copy and plays it in place. The take is kept; one Undo goes back."
                      : "Elastic Audio is not in this build."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }

            // Not available: the reason, held, and nothing to press but Close.
            Rectangle {
                objectName: "warpUnavailable"
                visible: !warpPanel.available
                width: parent.width
                height: unavailableText.implicitHeight + 2 * Theme.space3
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.caution
                Text {
                    id: unavailableText
                    anchors { fill: parent; margins: Theme.space3 }
                    wrapMode: Text.Wrap
                    text: warpPanel.unavailableReason
                    color: Theme.caution
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
            }

            // How: a ratio for the whole region, the markers, or the grid.
            Row {
                visible: warpPanel.available
                spacing: Theme.space1
                Repeater {
                    model: warpPanel.modes
                    SButton {
                        required property int index
                        required property string modelData
                        objectName: "warpMode" + modelData
                        text: modelData
                        active: index === warpPanel.mode
                        implicitHeight: 26
                        implicitWidth: 96
                        onClicked: { warpPanel.mode = index; warpPanel.problem = "" }
                    }
                }
            }

            // Ratio: new length over old.
            Row {
                visible: warpPanel.available && warpPanel.mode === 0
                width: parent.width
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 70
                    text: "Length"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Rectangle {
                    width: 90
                    height: 26
                    radius: Theme.radiusSmall
                    color: Theme.window
                    border.color: ratioInput.activeFocus ? Theme.accent : Theme.borderStrong
                    TextInput {
                        id: ratioInput
                        objectName: "warpRatio"
                        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                        verticalAlignment: TextInput.AlignVCenter
                        text: warpPanel.ratioText
                        color: Theme.text
                        selectionColor: Theme.selectionFill
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
                        onActiveFocusChanged: if (warpPanel.shell) warpPanel.shell.setTextEntry(activeFocus)
                        Keys.onEscapePressed: warpPanel.close()
                        Keys.onReturnPressed: warpPanel.apply()
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "times as long  (0.25 to 4; 2 is half speed)"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }

            // Markers: where each point of the region lands.
            Rectangle {
                visible: warpPanel.available && warpPanel.mode === 1
                width: parent.width
                height: Math.max(1, Math.min(warpPanel.markers.length, 6)) * 28 + 2
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.borderSubtle
                Text {
                    visible: warpPanel.markers.length === 0
                    anchors.centerIn: parent
                    text: "No warp markers on this region"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                ListView {
                    id: markerList
                    objectName: "warpMarkers"
                    anchors { fill: parent; margins: 1 }
                    clip: true
                    model: warpPanel.markers
                    delegate: Item {
                        id: markerRow
                        required property int index
                        required property var modelData
                        width: markerList.width
                        height: 28
                        Text {
                            id: markerNumber
                            anchors { left: parent.left; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                            width: 24
                            text: index + 1
                            color: Theme.accent
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                        }
                        Text {
                            anchors { left: markerNumber.right; verticalCenter: parent.verticalCenter }
                            text: modelData.from + "   →   " + modelData.to
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
                        }
                        Row {
                            id: markerButtons
                            visible: warpPanel.controller !== null
                            width: visible ? implicitWidth : 0
                            anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                            spacing: 2
                            Repeater {
                                model: [{ text: "-5", ms: -5 }, { text: "-1", ms: -1 }, { text: "+1", ms: 1 }, { text: "+5", ms: 5 }]
                                SButton {
                                    required property var modelData
                                    text: modelData.text
                                    implicitHeight: 22
                                    implicitWidth: 30
                                    onClicked: warpPanel.problem = warpPanel.controller.moveMarker(markerRow.index, modelData.ms)
                                }
                            }
                            SButton {
                                text: "×"
                                implicitHeight: 22
                                implicitWidth: 24
                                onClicked: warpPanel.problem = warpPanel.controller.removeMarker(markerRow.index)
                            }
                        }
                        Text {
                            anchors { right: markerButtons.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                            text: modelData.speed
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                        }
                    }
                }
            }

            Row {
                visible: warpPanel.available && warpPanel.mode === 1 && warpPanel.controller !== null
                spacing: Theme.space2
                SButton {
                    objectName: "warpAddMarker"
                    text: "Add at cursor"
                    implicitHeight: 24
                    implicitWidth: 110
                    onClicked: warpPanel.problem = warpPanel.controller.addMarkerAtCursor()
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Buttons move a marker by milliseconds; the clip's end is held"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }

            // Follow: what was played right, what counts as on time, how far.
            Row {
                visible: warpPanel.available && warpPanel.mode === 2
                z: 5   // the open list covers the rows below it
                spacing: Theme.space2
                ToolbarDropdown {
                    objectName: "warpReference"
                    caption: "FOLLOW"
                    width: 150
                    value: warpPanel.reference
                    values: warpPanel.references
                    onPicked: (value) => { warpPanel.reference = value; warpPanel.findHits() }
                }
                ToolbarDropdown {
                    objectName: "warpTolerance"
                    caption: "ON TIME WITHIN"
                    width: 104
                    value: warpPanel.tolerance + " ms"
                    values: ["5 ms", "10 ms", "15 ms", "20 ms", "30 ms"]
                    onPicked: (value) => { warpPanel.tolerance = parseInt(value); if (warpPanel.proposals.length > 0) warpPanel.findHits() }
                }
                ToolbarDropdown {
                    objectName: "warpStrength"
                    caption: "MOVE BY"
                    width: 76
                    value: Math.round(warpPanel.strength) + " %"
                    values: ["100 %", "75 %", "50 %", "25 %"]
                    onPicked: (value) => { warpPanel.strength = parseInt(value); if (warpPanel.proposals.length > 0) warpPanel.findHits() }
                }
                SButton {
                    objectName: "warpFind"
                    text: "Find hits"
                    implicitHeight: 28
                    implicitWidth: 80
                    onClicked: warpPanel.findHits()
                }
            }
            Rectangle {
                visible: warpPanel.available && warpPanel.mode === 2
                width: parent.width
                height: Math.max(1, Math.min(warpPanel.proposals.length, 7)) * 26 + 2
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.borderSubtle
                Text {
                    visible: warpPanel.proposals.length === 0
                    anchors.centerIn: parent
                    text: warpPanel.summary.length > 0 ? "Every hit is on time: nothing to move"
                                                       : "Find hits lists the ones that are off; nothing moves until Apply"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                ListView {
                    id: moveList
                    objectName: "warpMoves"
                    anchors { fill: parent; margins: 1 }
                    clip: true
                    model: warpPanel.proposals.length
                    delegate: Item {
                        id: moveRow
                        required property int index
                        // Undefined for the moment a shorter list replaces this one.
                        readonly property var move: warpPanel.proposals[index] || { at: "", offset: "", accepted: false, doubled: false }
                        width: moveList.width
                        height: 26
                        Rectangle {
                            id: tick
                            anchors { left: parent.left; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                            width: 14; height: 14
                            radius: 2
                            color: moveRow.move.accepted ? Theme.accent : Theme.window
                            border.color: moveRow.move.accepted ? Theme.accent : Theme.borderStrong
                        }
                        Text {
                            anchors { left: tick.right; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                            text: moveRow.move.at + "   " + moveRow.move.offset
                            color: moveRow.move.accepted ? Theme.text : Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
                        }
                        Text {
                            visible: moveRow.move.doubled
                            anchors { right: parent.right; rightMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                            text: "doubled hit: listen first"
                            color: Theme.caution
                            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: if (warpPanel.controller) warpPanel.controller.setAccepted(moveRow.index, !moveRow.move.accepted)
                        }
                    }
                }
            }
            Text {
                objectName: "warpSummary"
                visible: warpPanel.available && warpPanel.mode === 2 && warpPanel.summary.length > 0
                text: warpPanel.summary
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }

            // The algorithm: what kind of material is being stretched.
            Column {
                id: algoColumn
                visible: warpPanel.available
                width: parent.width
                spacing: 2
                Text {
                    text: "Algorithm"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Repeater {
                    model: warpPanel.algorithms
                    Rectangle {
                        required property int index
                        required property var modelData
                        readonly property bool chosen: index === warpPanel.algorithm
                        // A delegate has no parent while it is created.
                        width: algoColumn.width
                        height: 28
                        radius: Theme.radiusSmall
                        color: chosen ? Theme.selectionFill : (algoMouse.containsMouse ? Theme.hover : "transparent")
                        Rectangle {
                            visible: chosen
                            width: 3
                            height: parent.height
                            color: Theme.accent
                        }
                        Text {
                            anchors { left: parent.left; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                            text: modelData.label
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: chosen ? Font.DemiBold : Font.Normal }
                        }
                        Text {
                            anchors { right: parent.right; rightMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                            text: modelData.detail
                            color: Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                        }
                        MouseArea {
                            id: algoMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: warpPanel.algorithm = index
                        }
                    }
                }
            }

            Text {
                objectName: "warpProblem"
                visible: warpPanel.problem.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                text: warpPanel.problem
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                anchors.right: parent.right
                spacing: Theme.space2
                SButton {
                    objectName: "warpCancel"
                    text: warpPanel.available ? "Cancel" : "Close"
                    implicitHeight: 24
                    implicitWidth: 76
                    onClicked: warpPanel.close()
                }
                SButton {
                    objectName: "warpApply"
                    visible: warpPanel.available
                    text: "Apply"
                    active: true
                    implicitHeight: 24
                    implicitWidth: 76
                    onClicked: warpPanel.apply()
                }
            }
        }
    }
}
