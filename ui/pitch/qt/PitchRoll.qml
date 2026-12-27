// SPDX-License-Identifier: GPL-3.0-or-later
//
// The piano ruler and the note canvas.
// A fragment of PitchPanel.qml, spliced in at build time by qt/CMakeLists.txt
// where PitchPanel.qml says //#include "PitchRoll.qml"; it uses the ids pitchPanel,
// face and body from there, so it is not a standalone component.

    Rectangle {
        id: rollFace
        width: pitchPanel.canvasWidth + 58
        height: pitchPanel.canvasHeight + 2
        color: Theme.sunken
        border.color: Theme.borderSubtle
        radius: Theme.radiusSmall
        clip: true

        // A keyboard on its side: ivory throughout, the black keys
        // shorter on top, a seam under every white row.
        Rectangle {
            id: ruler
            x: 1; y: 1
            width: 56
            height: pitchPanel.canvasHeight
            color: "#d9dbde"
            Repeater {
                model: pitchPanel.rows
                Rectangle {
                    required property var modelData
                    y: modelData.y
                    width: modelData.black ? 34 : ruler.width
                    height: modelData.h
                    color: modelData.black ? "#1d2024" : "transparent"
                    radius: modelData.black ? 2 : 0
                    Rectangle {
                        visible: !modelData.black
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: "#9ba0a6"
                    }
                    Text {
                        visible: modelData.name.length > 0
                        anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                        text: modelData.name
                        color: "#30343a"
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                    }
                }
            }
        }

        Item {
            id: roll
            objectName: "pitchRoll"
            x: 58; y: 1
            width: pitchPanel.canvasWidth
            height: pitchPanel.canvasHeight

            // One lane per semitone, the black keys' darker, a line on each C.
            Repeater {
                model: pitchPanel.rows
                Rectangle {
                    required property var modelData
                    y: modelData.y
                    width: roll.width
                    height: modelData.h
                    color: modelData.black ? Qt.darker(Theme.sunken, 1.18) : "transparent"
                    Rectangle {
                        visible: modelData.name.length > 0
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.borderStrong
                    }
                }
            }

            // The session's beats, to see what is early or late.
            Repeater {
                model: pitchPanel.beatLines
                Rectangle {
                    required property var modelData
                    x: modelData
                    width: 1
                    height: roll.height
                    color: Theme.borderSubtle
                }
            }

            // Where each moved note was found.
            Repeater {
                model: pitchPanel.notes
                Rectangle {
                    required property var modelData
                    visible: modelData.moved
                    x: modelData.originX; y: modelData.originY
                    width: modelData.originW; height: modelData.h
                    radius: height / 2
                    color: "transparent"
                    border.color: Theme.textTertiary
                    border.width: 1
                    opacity: 0.8
                }
            }

            Repeater {
                model: pitchPanel.notes
                Rectangle {
                    required property var modelData
                    x: modelData.x; y: modelData.y
                    width: modelData.w; height: modelData.h
                    radius: height / 2
                    // Untouched notes are quieter: what will change stands out.
                    color: modelData.selected ? Theme.accent : Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b,
                                                                       modelData.edited ? 0.65 : 0.3)
                    border.color: modelData.selected ? Theme.highlight : Qt.darker(Theme.accent, 1.4)
                    border.width: modelData.selected ? 2 : 1
                    Text {
                        visible: parent.width > implicitWidth + 8
                        anchors { left: parent.left; leftMargin: 6; bottom: parent.top; bottomMargin: 1 }
                        text: modelData.label
                        color: modelData.selected ? Theme.text : Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
                    }
                }
            }

            // The pitch as sung (grey) and as it will sound (white).
            Canvas {
                id: contours
                anchors.fill: parent
                onPaint: {
                    const g = getContext("2d")
                    g.reset()
                    function draw(curves, colour, width) {
                        g.lineWidth = width
                        g.strokeStyle = colour
                        for (const c of curves) {
                            g.beginPath()
                            g.moveTo(c[0], c[1])
                            for (let k = 2; k + 1 < c.length; k += 2) g.lineTo(c[k], c[k + 1])
                            g.stroke()
                        }
                    }
                    draw(pitchPanel.sungCurves, "#8b929a", 1.2)
                    draw(pitchPanel.resultCurves, "#eef1f3", 1.8)
                }
                Connections {
                    target: pitchPanel
                    function onSungCurvesChanged() { contours.requestPaint() }
                    function onResultCurvesChanged() { contours.requestPaint() }
                }
            }
            Rectangle {
                objectName: "pitchSelectionBox"
                readonly property var box: pitchPanel.selectionBox
                visible: box !== undefined && box.w !== undefined
                x: visible ? box.x : 0
                y: visible ? box.y : 0
                width: visible ? box.w : 0
                height: visible ? box.h : 0
                color: Qt.rgba(Theme.highlight.r, Theme.highlight.g, Theme.highlight.b, 0.12)
                border.color: Theme.highlight
            }
            Text {
                anchors { right: parent.right; top: parent.top; margins: 4 }
                text: "grey: as sung    white: as it will sound"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }

            MouseArea {
                anchors.fill: parent
                enabled: pitchPanel.canEdit
                property real startX: 0
                property real startY: 0
                onPressed: (mouse) => {
                    startX = mouse.x
                    startY = mouse.y
                    pitchPanel.pressedAt(mouse.x, mouse.y, mouse.modifiers)
                }
                onPositionChanged: (mouse) => pitchPanel.draggedBy(mouse.x - startX, mouse.y - startY)
                onReleased: pitchPanel.released()
                onCanceled: pitchPanel.released()
                onWheel: (wheel) => {
                    const turn = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y : wheel.angleDelta.x
                    if (turn !== 0) pitchPanel.scrolled(turn < 0 ? 0.15 : -0.15)
                }
            }

            // Where Align would put each note. Above the canvas's own mouse
            // area: the tag is what refuses a move.
            Repeater {
                model: pitchPanel.proposals
                Item {
                    id: ghost
                    required property var modelData
                    readonly property color tint: modelData.accepted ? Theme.highlight : Theme.textSecondary
                    x: modelData.x; y: modelData.y
                    width: modelData.w; height: modelData.h
                    Rectangle {
                        anchors.fill: parent
                        visible: ghost.modelData.accepted
                        radius: height / 2
                        color: "transparent"
                        border.color: ghost.tint
                        border.width: 2
                    }
                    Rectangle {
                        objectName: "pitchProposal_" + ghost.modelData.note
                        anchors { left: parent.left; top: parent.bottom; topMargin: 2 }
                        width: tagText.implicitWidth + 10
                        height: 18
                        radius: Theme.radiusSmall
                        color: Theme.raised
                        border.color: ghost.tint
                        Text {
                            id: tagText
                            anchors.centerIn: parent
                            text: ghost.modelData.label
                            color: ghost.tint
                            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; strikeout: !ghost.modelData.accepted }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: pitchPanel.proposalToggled(ghost.modelData.note)
                        }
                    }
                }
            }
        }
    }
