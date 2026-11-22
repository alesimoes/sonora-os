// SPDX-License-Identifier: GPL-3.0-or-later
//
// The editor of one insert, built from the engine's catalog alone
// (ADR-0011 §2.6, ADR-0012 §8, ADR-0057), the same for every plugin: the
// controls grouped in the sections the plugin declares, each drawn as the
// plugin asks (a knob, a fader, a switch, a row of choices) or, when it
// says nothing, a knob for a continuous parameter, a switch for a toggle, a
// row of choices for a few labelled steps. Values show with their unit.
// Dragging a control sends PluginParameterChange while it moves and records
// the end of the gesture in the session; Alt-click returns it to its
// default.
//
// What the plugin publishes is drawn by InsertTelemetry: the curves
// (an EQ's response, a compressor's transfer curve) and the meters (gain
// reduction, input and output level), from the telemetry the engine
// forwards, each graph with a title and named axes. Nothing with no data is
// drawn (an empty plot reads as silence): one line says it is waiting. The
// graphs sit above the controls while the plug-in runs and has data, and
// below them otherwise; a faulted plug-in leads with its reason. The header carries bypass and
// A/B compare: B starts as a copy of A, and each toggle plays the other set
// as one undoable gesture. Presets are not here: the engine's preset store
// has no interface message yet.
//
// A plug-in that declares a band layout (a multiband) draws its parameters as
// BandPanel: the crossover strip and one coloured column per band.
//
// A faulted insert shows the engine's reason at the top with what can be
// done about it: retry the chain, take the insert out of it, or remove it.
//
// Editor opens the plug-in's own window through the engine (ADR-0088); the
// banner under the header says whether it is opening or open, or why it
// cannot open or closed, and these controls stay as its stand-in.
import QtQuick
import Sonora

Item {
    id: panelRoot
    required property ShellModel shell
    property InsertModel inserts: null
    readonly property var info: inserts !== null ? inserts.panelSlotInfo : ({})
    readonly property var editor: inserts !== null ? inserts.panelEditor : ({})
    readonly property bool banded: inserts !== null && inserts.panelBands.active === true
    readonly property bool trimmed: inserts !== null && inserts.panelTrim.active === true

    // The engine computes the spectrum only for an editor that is on screen:
    // a hidden or minimised window stops it.
    Binding {
        target: panelRoot.inserts
        property: "graphsVisible"
        when: panelRoot.inserts !== null
        value: panelRoot.visible && panelRoot.inserts !== null && panelRoot.inserts.panelOpen
               && panelRoot.Window.visibility !== Window.Minimized && panelRoot.Window.visibility !== Window.Hidden
    }

    // Behind the panel: a click closes it, the mixer stays visible.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: panelRoot.inserts.closePanel()
    }

    Rectangle {
        id: panel
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: Theme.space3 }
        // Dragged by its left edge, remembered, never wider than the window leaves.
        width: Math.min(panelRoot.inserts !== null ? panelRoot.inserts.panelWidth : Theme.insertPanelMinWidth,
                        parent.width - 2 * Theme.space6)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }  // a click inside does not close it

        // The edge toward the mixer: a soft shadow, and the handle that sets
        // the panel's width (ADR-0304).
        Item {
            id: edge
            objectName: "insertPanelResize"
            anchors { right: parent.left; top: parent.top; bottom: parent.bottom }
            width: 10
            Rectangle {
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                width: 3
                color: grab.containsMouse || grab.pressed ? Theme.accent : Theme.shadow
            }
            MouseArea {
                id: grab
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeHorCursor
                property real startX: 0
                property real startWidth: 0
                onPressed: (m) => {
                    startX = mapToItem(panelRoot, m.x, 0).x
                    startWidth = panel.width
                }
                onPositionChanged: (m) => {
                    if (pressed && panelRoot.inserts !== null)
                        panelRoot.inserts.setPanelWidth(Math.round(startWidth + startX - mapToItem(panelRoot, m.x, 0).x))
                }
            }
        }

        Column {
            id: head
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space1
            Item {
                width: parent.width
                height: titleText.implicitHeight
                Text {
                    id: titleText
                    objectName: "insertPanelTitle"
                    anchors { left: parent.left; right: doneButton.left; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: panelRoot.inserts !== null ? panelRoot.inserts.panelTitle : ""
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                }
                SButton {
                    id: doneButton
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    text: "Done"
                    implicitHeight: 22
                    onClicked: panelRoot.inserts.closePanel()
                }
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: panelRoot.inserts !== null ? panelRoot.inserts.panelSubtitle : ""
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                spacing: Theme.space1
                topPadding: Theme.space1
                SButton {
                    objectName: "insertPanelBypass"
                    text: "Bypass"
                    implicitHeight: 22
                    active: panelRoot.info.bypass === true
                    activeColour: Theme.bypass
                    onClicked: panelRoot.inserts.toggleBypass(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot)
                }
                // A/B compare: the lit state is the second set.
                SButton {
                    objectName: "insertPanelCompare"
                    text: "A/B  " + (panelRoot.inserts !== null ? panelRoot.inserts.compareSlot : "A")
                    implicitHeight: 22
                    active: panelRoot.inserts !== null && panelRoot.inserts.compareSlot === "B"
                    onClicked: panelRoot.inserts.toggleCompare()
                }
                SButton {
                    text: panelRoot.info.active === false ? "Make active" : "Make inactive"
                    implicitHeight: 22
                    onClicked: panelRoot.inserts.setActive(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot,
                                                           panelRoot.info.active === false)
                }
                // The plug-in's own editor: lit while it is opening or open.
                SButton {
                    objectName: "insertPanelEditor"
                    visible: panelRoot.editor.available === true
                    text: "Editor"
                    implicitHeight: 22
                    active: panelRoot.editor.state === "open" || panelRoot.editor.state === "opening"
                    onClicked: panelRoot.inserts.toggleEditor()
                }
                // Destructive, so apart from Editor and in the danger colour.
                Item { width: Theme.space4; height: 1 }
                SButton {
                    objectName: "insertPanelRemove"
                    text: "Remove"
                    implicitHeight: 22
                    activeColour: Theme.alarm
                    active: true
                    onClicked: panelRoot.inserts.remove(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot)
                }
            }

            EditorStatusBanner {
                width: parent.width
                editor: panelRoot.editor
                onDismissed: panelRoot.inserts.dismissEditorBanner()
            }

            // The fault, loud, with what to do about it.
            Rectangle {
                objectName: "insertPanelFault"
                visible: panelRoot.info.faulted === true
                width: parent.width
                height: visible ? faultColumn.implicitHeight + 2 * Theme.space2 : 0
                radius: Theme.radius
                color: Theme.alarmSurface
                border.color: Theme.alarm
                Column {
                    id: faultColumn
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
                    spacing: Theme.space1
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: panelRoot.info.missing === true ? "NOT INSTALLED" : "NOT RUNNING"
                        color: Theme.alarm
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                    }
                    Text {
                        objectName: "insertPanelFaultText"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: panelRoot.info.fault !== undefined ? panelRoot.info.fault : ""
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Row {
                        spacing: Theme.space1
                        SButton {
                            text: "Retry"
                            implicitHeight: 22
                            available: panelRoot.shell.implemented("plugin.retry")
                            onClicked: panelRoot.shell.invoke("plugin.retry", panelRoot.inserts.panelTrack)
                        }
                        SButton {
                            text: "Make inactive"
                            implicitHeight: 22
                            onClicked: panelRoot.inserts.setActive(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot, false)
                        }
                    }
                }
            }
        }

        Rectangle {
            id: rule
            anchors { left: parent.left; right: parent.right; top: head.bottom; topMargin: Theme.space3 }
            height: 1
            color: Theme.borderSubtle
        }

        Flickable {
            id: flick
            objectName: "insertPanelFlick"
            anchors { left: parent.left; right: parent.right; top: rule.bottom; bottom: parent.bottom
                      margins: Theme.space4; topMargin: Theme.space3 }
            clip: true
            contentHeight: body.height
            boundsBehavior: Flickable.StopAtBounds
            // The controls lead; the graphs follow them. Only a running plug-in
            // with data to draw puts its graphs first (an EQ's nodes are
            // dragged there), so a fault shows its reason and the controls,
            // and no plot is drawn for nothing.
            Item {
                id: body
                width: flick.width
                height: params.height + telemetry.height + (telemetry.height > 0 ? Theme.space3 : 0)
                InsertTelemetry {
                    id: telemetry
                    inserts: panelRoot.inserts
                    width: flick.width
                    y: telemetry.anyData && panelRoot.info.faulted !== true ? 0 : params.height + Theme.space3
                }
                Column {
                    id: params
                    width: flick.width
                    y: telemetry.anyData && panelRoot.info.faulted !== true ? telemetry.height + Theme.space3 : 0
                    // Visible but not reachable while the plug-in is not running.
                    enabled: panelRoot.info.faulted !== true
                    opacity: enabled ? 1 : 0.45
                    spacing: Theme.space2
                    Text {
                        visible: text.length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: panelRoot.inserts !== null ? panelRoot.inserts.panelNote : ""
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    // A plug-in that declares a band layout gets the banded view
                    // (ADR-0308) in place of the generic sections.
                    Loader {
                        objectName: "insertBandPanel"
                        active: panelRoot.banded
                        visible: active
                        // No explicit size on the Loader: it takes the item's, and the
                        // item takes the width here. A Loader height bound to item.height
                        // is a loop that left the Column at height 0 and the controls
                        // outside its box deaf to the pointer.
                        sourceComponent: BandPanel {
                            width: params.width
                            inserts: panelRoot.inserts
                            popupParent: panel
                        }
                    }
                    // A plug-in that declares a trim layout (ADR-0345) gets the
                    // trim faceplate above its generic sections.
                    Loader {
                        objectName: "insertTrimPanel"
                        active: panelRoot.trimmed
                        visible: active
                        sourceComponent: TrimPanel {
                            width: params.width
                            inserts: panelRoot.inserts
                        }
                    }
                    Repeater {
                        model: panelRoot.inserts !== null && !panelRoot.banded ? panelRoot.inserts.panelSections : []
                        InsertParamSection {
                            inserts: panelRoot.inserts
                            popupParent: panel
                            width: params.width
                        }
                    }
                }
            }
        }
    }
}
