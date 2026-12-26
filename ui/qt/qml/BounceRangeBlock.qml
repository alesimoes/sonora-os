// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's RANGE block (ADR-0302): Whole session, the Edit
// selection, the loop range, two typed times or a timeline marker; the tail that lets effects
// ring out past the end; and the warm-up the engine plays first and
// discards. What it shows is the plan the OK button sends (owner.range, from
// SessionModel::bounceRange): a refusal is written here before OK, not found
// out after the take.
import QtQuick
import Sonora

Column {
    id: block
    required property var owner
    width: parent.width
    spacing: Theme.space2

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }
    component Field: Rectangle {
        id: field
        property alias text: input.text
        property alias input: input
        // The window's value: typing breaks a text binding, so a reset when
        // the window opens comes in through here.
        property string source: ""
        onSourceChanged: if (input.text !== source) input.text = source
        Component.onCompleted: input.text = source
        signal edited()
        width: 96; height: 24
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
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            onActiveFocusChanged: block.owner.shell.setTextEntry(activeFocus)
            Keys.onEscapePressed: focus = false
            onTextEdited: field.edited()
        }
    }

    Overline { text: "RANGE" }
    BounceChoice {
        objectName: "bounceRange"
        key: "bounceRange"
        owner: block.owner
        options: [
            { value: "whole", label: "Whole session", name: "bounceRangeWhole" },
            { value: "selection", name: "bounceRangeSelection",
              label: owner.range.selectionAvailable ? "Selection" : "No selection",
              available: owner.range.selectionAvailable },
            { value: "loop", name: "bounceRangeLoop",
              label: owner.range.loopAvailable ? "Loop range" : "No loop range",
              available: owner.range.loopAvailable },
            { value: "custom", label: "Custom", name: "bounceRangeCustom" },
            { value: "marker", name: "bounceRangeMarker",
              label: owner.range.markersAvailable ? "Marker" : "No markers",
              available: owner.range.markersAvailable }
        ]
        value: owner.rangeKind
        onChosen: (v) => owner.setRangeKind(v)
    }
    // The picker: every marker with the range it gives, a point marker
    // running to the next one (bounce_range_markers.h).
    BounceChoice {
        objectName: "bounceMarkerPicker"
        key: "bounceMarker"
        owner: block.owner
        visible: owner.rangeKind === "marker" && owner.markers.length > 0
        options: owner.markers.map((m, i) => ({
            value: m.id, name: "bounceMarkerPick" + i,
            label: m.name + "   " + m.text + (m.range ? "" : "   (to the next marker)") }))
        value: owner.markerId
        onChosen: (v) => owner.setMarker(v)
    }
    Row {
        visible: owner.rangeKind === "custom"
        spacing: Theme.space2
        Overline { text: "START"; anchors.verticalCenter: parent.verticalCenter }
        Field {
            objectName: "bounceRangeStart"
            width: 120
            source: owner.customStart
            onEdited: { owner.customStart = text; owner.refreshRange() }
        }
        Overline { text: "END"; anchors.verticalCenter: parent.verticalCenter }
        Field {
            objectName: "bounceRangeEnd"
            width: 120
            source: owner.customEnd
            onEdited: { owner.customEnd = text; owner.refreshRange() }
        }
    }
    Text {
        objectName: "bounceRangeCustomHint"
        visible: owner.rangeKind === "custom"
        width: parent.width
        wrapMode: Text.Wrap
        text: "Type the times as the main counter reads: " + owner.session.bounceRangeHint()
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    Text {
        objectName: "bounceRangeSummary"
        visible: owner.range.ok
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.rangeKind === "whole"
              ? "The whole session, from the start to the end of the last region."
              : "From " + owner.range.startText + " to " + owner.range.endText + "."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        objectName: "bounceRangeWhy"
        visible: !owner.range.ok
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.range.why
        color: Theme.alarm
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }

    Row {
        spacing: Theme.space2
        SButton {
            objectName: "bounceTail"
            text: "Let effect tails ring out"; implicitWidth: 168
            active: owner.range.tailOn
            onClicked: owner.setTail(!owner.range.tailOn)
        }
        Field {
            objectName: "bounceTailLength"
            width: 56
            opacity: owner.range.tailOn ? 1.0 : 0.45
            enabled: owner.range.tailOn
            source: owner.tailText
            onEdited: { owner.tailText = text; owner.refreshRange() }
        }
        Overline { text: "S"; anchors.verticalCenter: parent.verticalCenter }
    }
    Row {
        visible: owner.shell.bounceRangeAvailable
        spacing: Theme.space2
        Overline { text: "WARM-UP"; anchors.verticalCenter: parent.verticalCenter }
        Field {
            objectName: "bounceWarmUp"
            width: 56
            source: owner.prerollText
            onEdited: { owner.prerollText = text; owner.refreshRange() }
        }
        Overline { text: "S"; anchors.verticalCenter: parent.verticalCenter }
    }
    Text {
        objectName: "bounceRangeHelp"
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.shell.bounceRangeAvailable
              ? "The file holds only the range plus the tail. The engine plays the warm-up first and discards it, so plug-ins settle before the start."
              : "The file holds only the range plus the tail. This engine has no warm-up."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    Text {
        objectName: "bounceRangeLength"
        visible: owner.range.ok
        text: "File length " + owner.range.lengthText
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }
    Text {
        objectName: "bounceRangeName"
        visible: owner.range.ok && owner.range.stamp.length > 0 && owner.nameInput.text.length === 0
        width: parent.width
        wrapMode: Text.Wrap
        text: "Default file name ends with \"Bounce " + owner.range.stamp + "\"."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
