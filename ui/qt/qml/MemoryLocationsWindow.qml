// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Memory Locations window: Pro Tools' Window > Memory Locations,
// floating over the Edit or Mix window. Every marker of the session in time
// order, numbered; a selection marker shows its range. A click on a row
// recalls it (the selection moves there), the row's × clears it, one undo
// step; New adds one where marker.add would, through the same command.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property ShellModel shell
    required property SessionModel session
    // What a drag on the title moves: the item holding the window.
    property Item mover: win
    readonly property int rowHeight: 24
    readonly property int shownRows: 8

    width: 740
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: session.memoryLocationsOpen
    // Held until the next try: why a typed Start or End was not taken.
    property string timeRefusal
    // Re-read when the selection moves or the list changes.
    property int selectedRow: -1
    function reread() { selectedRow = session.selectedMarkerRow() }
    Connections {
        target: win.session
        function onSelectionChanged() { win.reread() }
        function onMarkersChanged() { win.reread() }
    }

    // Taken by the window: a click on it never reaches the timeline beneath.
    MouseArea { anchors.fill: parent }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        spacing: Theme.space2

        // --- title: drag to move ---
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
                text: "Memory Locations"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "memoryLocationsClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.shell.invoke("window.memory_locations", -1)
            }
        }

        Text {
            objectName: "memoryLocationsRefusal"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: win.timeRefusal
            color: Theme.record
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        // Column captions over the list.
        Item {
            width: parent.width
            height: 14
            Repeater {
                model: [["#", 2], ["NAME", 40], ["START", 155], ["END", 242], ["LENGTH", 329], ["RECALLS", 424]]
                Text {
                    required property var modelData
                    x: modelData[1]
                    text: modelData[0]
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                }
            }
        }

        Rectangle {
            width: parent.width
            height: win.rowHeight * win.shownRows + 2
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.borderSubtle

            Text {
                anchors.centerIn: parent
                width: parent.width - 2 * Theme.space4
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                visible: list.count === 0
                text: "No markers. New, or the Markers ruler's +, adds one at the insertion point, or over the selection."
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }

            ListView {
                id: list
                objectName: "memoryLocationsList"
                anchors { fill: parent; margins: 1 }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: win.session.markers
                delegate: Rectangle {
                    id: row
                    objectName: "memoryLocationRow"
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: win.rowHeight
                    readonly property bool picked: win.selectedRow === index
                    color: picked ? Theme.selectionFill : area.containsMouse ? Theme.hover : "transparent"
                    MouseArea {
                        id: area
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: win.session.recallMarker(row.index)
                    }
                    Rectangle {  // a flag, as the ruler draws it; a bar under it for a range
                        x: Theme.space1; anchors.verticalCenter: parent.verticalCenter
                        width: 7; height: 10
                        color: Theme.marker
                        opacity: row.modelData.range ? 0.6 : 1.0
                    }
                    Text {
                        x: 14; width: 20
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.number
                        color: Theme.textTertiary
                        horizontalAlignment: Text.AlignRight
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                    }
                    Text {
                        objectName: "memoryLocationName"
                        x: 39; width: 110
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.name
                        elide: Text.ElideRight
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                    }
                    MarkerTimeField {
                        objectName: "memoryLocationStart"
                        x: 154; width: 84
                        anchors.verticalCenter: parent.verticalCenter
                        shell: win.shell
                        text: row.modelData.start
                        onEntered: (t) => win.timeRefusal = win.session.setMarkerTime(row.index, false, t)
                    }
                    MarkerTimeField {
                        objectName: "memoryLocationEnd"
                        x: 241; width: 84
                        anchors.verticalCenter: parent.verticalCenter
                        shell: win.shell
                        text: row.modelData.end
                        onEntered: (t) => win.timeRefusal = win.session.setMarkerTime(row.index, true, t)
                    }
                    Text {
                        x: 328; width: 84
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.length
                        elide: Text.ElideRight
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                    }
                    // What this location recalls besides its position (ADR-0137).
                    // Zoom and Track layout are dimmed until a view is stored:
                    // a toggle on nothing would lie.
                    Row {
                        x: 424; anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.space1
                        SButton {
                            objectName: "memoryLocationZoom"
                            text: "Zoom"; implicitWidth: 44; implicitHeight: 18; fontPx: Theme.textSmall
                            available: row.modelData.hasView
                            active: row.modelData.recallZoom
                            onClicked: win.session.setMarkerViewPart(row.index, true, !row.modelData.recallZoom)
                        }
                        SButton {
                            objectName: "memoryLocationTracks"
                            text: "Track layout"; implicitWidth: 78; implicitHeight: 18; fontPx: Theme.textSmall
                            available: row.modelData.hasView
                            active: row.modelData.recallTracks
                            onClicked: win.session.setMarkerViewPart(row.index, false, !row.modelData.recallTracks)
                        }
                        SButton {
                            objectName: "memoryLocationStoreView"
                            text: "Store view"; implicitWidth: 68; implicitHeight: 18; fontPx: Theme.textSmall
                            onClicked: win.session.storeMarkerView(row.index)
                        }
                        SButton {
                            objectName: "memoryLocationClearView"
                            text: "Clear view"; implicitWidth: 68; implicitHeight: 18; fontPx: Theme.textSmall
                            available: row.modelData.hasView
                            onClicked: win.session.clearMarkerView(row.index)
                        }
                    }
                    SButton {
                        objectName: "memoryLocationRemove"
                        anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                        text: "×"; implicitWidth: 20; implicitHeight: 18; fontPx: Theme.textSmall
                        onClicked: win.session.removeMarker(row.index)
                    }
                }
            }
        }

        Row {
            spacing: Theme.space2
            SButton {
                objectName: "memoryLocationsNew"
                text: "New…"; implicitWidth: 90; fontPx: Theme.textSmall
                onClicked: win.shell.invoke("marker.add", -1)
            }
        }

        // --- Sections: a selection marker moved or copied to the insertion
        // point (ADR-0116). Typing in the field locates there, as the main
        // counter does; the buttons then act on that point.
        Rectangle { width: parent.width; height: 1; color: Theme.borderSubtle }
        Text {
            text: "SECTIONS"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
        }
        Row {
            spacing: Theme.space2
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Destination"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            CounterField {
                objectName: "arrangementDestination"
                anchors.verticalCenter: parent.verticalCenter
                width: 150
                shell: win.shell
                session: win.session
                fontPx: Theme.textBody
                text: win.session.arrangementDestination
            }
        }
        Text {
            visible: sectionList.count === 0
            width: parent.width
            wrapMode: Text.Wrap
            text: "No sections. A selection marker over a range is a section."
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        ListView {
            id: sectionList
            objectName: "arrangementList"
            width: parent.width
            height: Math.min(count, 4) * win.rowHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: win.session.arrangementSections
            delegate: Item {
                id: sec
                objectName: "arrangementRow"
                required property var modelData
                width: ListView.view.width
                height: win.rowHeight
                Text {
                    x: Theme.space1; width: 150
                    anchors.verticalCenter: parent.verticalCenter
                    text: sec.modelData.name
                    elide: Text.ElideRight
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                }
                Text {
                    x: 160; width: 130
                    anchors.verticalCenter: parent.verticalCenter
                    text: sec.modelData.start + " · " + sec.modelData.length
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
                Row {
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: Theme.space1
                    SButton {
                        objectName: "arrangementMove"
                        text: "Move to"; implicitWidth: 80; implicitHeight: 20; fontPx: Theme.textSmall
                        onClicked: win.session.arrangementApply(sec.modelData.row, true)
                    }
                    SButton {
                        objectName: "arrangementCopy"
                        text: "Copy to"; implicitWidth: 80; implicitHeight: 20; fontPx: Theme.textSmall
                        onClicked: win.session.arrangementApply(sec.modelData.row, false)
                    }
                }
            }
        }
        Text {  // held: the refusal, or what the edit left, until the next try
            objectName: "arrangementNotice"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: win.session.arrangementNotice
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: "A click selects a location: its range, or up to the next marker; Space plays it and Delete removes the marker. Click Start or End to type a new time (an empty End makes a point). On the ruler, drag a marker or the lower edge of its range, or right-click it. Store view keeps the zoom and the track layout of the Edit window with a location; Zoom and Track layout choose what a recall restores."
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }
}
