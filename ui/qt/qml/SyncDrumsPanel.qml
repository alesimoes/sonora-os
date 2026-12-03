// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the drums' analysis found, in the Review step (design 18.8), two
// columns side by side, read-only: the tempo windows with what Apply does
// to the tempo map, and the run-overs (each a jump to its place) with the
// kit figures. The kit itself is confirmed in the Drums step before this
// is ever shown. Draws what SyncDrumsController says.
import QtQuick
import Sonora

Item {
    id: panel
    required property var drums
    objectName: "stDrumsPanel"
    visible: drums.alignDrums
    // The window gives it more when the operator makes the sheet taller.
    property real panelHeight: 196
    height: visible ? panelHeight : 0
    clip: true

    // The windows take a bit less than half; the run-overs take the rest.
    readonly property int gap: Theme.space3
    readonly property real share: Math.max(0, width - 2 * Theme.space2 - gap)
    readonly property real tempoW: Math.max(320, share * 0.45)
    readonly property real restWidth: Math.max(160, share - tempoW)
    // Room each list keeps on its right for its scroll bar.
    readonly property int barW: 12

    component Heading: Text {
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    // A list's scroll bar: drawn above the list, so a press on it scrolls
    // and never reaches a row (a run-over's jump).
    component ListBar: StripScrollBar {
        vertical: true
        z: 2
        width: 12  // panel.barW: an inline component does not see the file's ids
    }
    component Line: Text {
        width: parent ? parent.width : 0
        elide: Text.ElideRight
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.sunken
    }

    // The windowed tempo and what happens to the map.
    Item {
        id: tempoCol
        x: Theme.space2
        y: Theme.space1
        width: panel.tempoW
        height: panel.height - 2 * Theme.space1
        Heading { id: tempoHead; text: "Tempo windows" }
        Column {
            id: tempoTop
            anchors { top: tempoHead.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right }
            spacing: 2
            Line { objectName: "stReviewDrumsLine"; visible: text.length > 0; text: panel.drums.drumsLine; color: Theme.textSecondary }
            Line { objectName: "stOneTempo"; visible: text.length > 0; text: panel.drums.oneTempo }
        }
        ListView {
            id: windowList
            objectName: "stWindows"
            anchors { top: tempoTop.bottom; topMargin: 2; left: parent.left; right: parent.right; bottom: tempoFoot.top
                      rightMargin: panel.barW }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            visible: panel.drums.windowCount > 1
            model: panel.drums.windows
            delegate: Text {
                required property var modelData
                required property int index
                objectName: "stWindow_" + index
                width: windowList.width
                height: 20
                elide: Text.ElideRight
                text: modelData.text
                color: modelData.used ? Theme.text : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }
        ListBar { flick: windowList; thumbName: "stWindowsBar"; visible: windowList.visible && contentSize > viewSize + 0.5
                  anchors { right: parent.right; top: windowList.top; bottom: windowList.bottom } }
        Column {
            id: tempoFoot
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            spacing: 2
            Text {
                visible: panel.drums.musicalWarning
                width: parent.width
                elide: Text.ElideRight
                text: "MIDI and instrument tracks follow the new map; their notes may move against the audio."
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Line {
                objectName: "stTempoMapPlan"
                text: panel.drums.writeTempoMap
                      ? "Apply writes the tempo map (" + panel.drums.windowCount
                        + (panel.drums.windowCount === 1 ? " window" : " windows") + ") as its own Undo Tempo step."
                      : "The tempo map is left as it is (Write the tempo map is off in Setup)."
                color: Theme.textSecondary
            }
        }
    }

    // Run-overs and what the kit alignment does.
    Item {
        id: runCol
        x: tempoCol.x + panel.tempoW + panel.gap
        y: Theme.space1
        width: panel.restWidth
        height: panel.height - 2 * Theme.space1
        Heading { id: runHead; text: "Run-over kicks (click to go there)" }
        ListView {
            id: runList
            objectName: "stRunovers"
            anchors { top: runHead.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right; bottom: figuresText.top
                      rightMargin: panel.barW }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: panel.drums.runovers
            delegate: Text {
                required property var modelData
                required property int index
                objectName: "stRunover_" + index
                width: runList.width
                height: 20
                elide: Text.ElideRight
                text: modelData.text
                color: modelData.fixed ? Theme.text : Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                MouseArea { anchors.fill: parent; onClicked: panel.drums.locateRunover(parent.index) }
            }
        }
        ListBar { flick: runList; thumbName: "stRunoversBar"
                  anchors { right: parent.right; top: runList.top; bottom: runList.bottom } }
        Text {
            id: figuresText
            objectName: "stKitFigures"
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            height: text.length > 0 ? 20 : 0
            elide: Text.ElideRight
            text: panel.drums.figures
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
