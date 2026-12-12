// SPDX-License-Identifier: GPL-3.0-or-later
//
// One 28x28 toolbar button drawn from an SVG in ui/qt/icons. The SVGs use
// currentColor, which Qt's SVG loader draws black, so the Icon item writes the
// Theme colour into the SVG before rasterising it (idle, hover, active) (idle, hover, active). The tooltip reads
// "Name (key)" with the key of the ACTIVE profile for `command`, so a Logic
// profile shows Logic's keys. An unavailable command is dimmed but still
// clickable, so the status line can say why (as SButton does).
import QtQuick
import Sonora

Item {
    id: b
    objectName: command.length > 0 ? "btn:" + command : ""
    required property ShellModel shell
    property string icon
    property string name
    // What a click sends; the key shown is this command's key.
    property string command
    property bool active: false
    property bool available: command.length === 0 || shell.implemented(command)
    property color activeColour: Theme.accent
    // A button that shares its key with another (Stop and Play on Space)
    // shows none.
    property bool showKey: true
    property real iconSize: 24
    // A word instead of the glyph (the edit modes): the button is as wide as
    // the word plus its padding, so it never clips.
    property string label
    // The sub-modes of a tool (Trim, Grabber; ADR-0376): [word, command,
    // short mark] per mode, and the word now in force. A right-click or a
    // press and hold opens the list under the button; the button shows the
    // short mark of any mode but the first, and its tooltip names it.
    property var choices: []
    property string choice: ""
    property bool popupOpen: false
    readonly property string mark: {
        for (let i = 0; i < choices.length; ++i) {
            if (choices[i][0] === choice) return choices[i][2]
        }
        return ""
    }
    // Forced by a test; the real source is the mouse.
    property bool hot: area.containsMouse
    readonly property string key: {
        const profile = shell.profileName   // re-read when the profile changes
        return showKey && command.length > 0 && profile.length > 0 ? b.pretty(shell.keyFor(command)) : ""
    }
    readonly property string shownName: mark.length > 0 ? name + ": " + choice : name
    readonly property string tipText: key.length > 0 ? shownName + " (" + key + ")" : shownName
    signal clicked()

    function pretty(spec) {
        if (spec.length === 0) return ""
        return spec.split("+").map(p => p.length ? p.charAt(0).toUpperCase() + p.slice(1) : p).join("+")
    }

    implicitWidth: label.length > 0 ? caption.implicitWidth + 10 : 28
    implicitHeight: 28
    width: implicitWidth
    height: implicitHeight
    opacity: available ? 1.0 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: name
    Accessible.onPressAction: b.clicked()

    Rectangle {
        anchors.fill: parent
        radius: 4
        color: b.active ? Qt.alpha(b.activeColour, 0.22) : (b.hot && b.available ? Theme.hover : "transparent")
    }
    Icon {
        id: glyph
        objectName: "icon"
        anchors.centerIn: parent
        visible: b.label.length === 0
        width: b.iconSize; height: b.iconSize
        name: b.icon
        color: b.active ? b.activeColour : (b.hot ? Theme.text : Theme.textSecondary)
    }
    Text {
        id: caption
        objectName: "label"
        anchors.centerIn: parent
        visible: b.label.length > 0
        text: b.label
        color: b.active ? b.activeColour : (b.hot ? Theme.text : Theme.textSecondary)
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: b.active ? Font.DemiBold : Font.Normal }
    }
    Text {
        objectName: "modeMark"
        visible: b.mark.length > 0
        anchors { right: parent.right; bottom: parent.bottom; rightMargin: 1; bottomMargin: 0 }
        text: b.mark
        color: b.activeColour
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold }
    }
    MouseArea {
        id: area
        objectName: "buttonArea"
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: (m) => {
            if (m.button === Qt.RightButton) {
                if (b.choices.length > 0) b.popupOpen = !b.popupOpen
                return
            }
            b.popupOpen = false
            if (b.command.length > 0) b.shell.invoke(b.command, -1)
            b.clicked()
        }
        // A handled press-and-hold swallows the click: only a button with a list takes it.
        onPressAndHold: (m) => {
            if (b.choices.length > 0) b.popupOpen = true
            else m.accepted = false
        }
    }
    Rectangle {
        id: modeList
        objectName: "modeList"
        visible: b.popupOpen && b.choices.length > 0
        z: 60
        y: b.height + 2
        width: 96
        height: modeCol.height + 2
        radius: Theme.radius
        color: Theme.raised
        border.color: Theme.borderStrong
        HoverHandler { id: modeHover }
        Column {
            id: modeCol
            x: 1; y: 1
            width: modeList.width - 2
            Repeater {
                model: b.choices
                Rectangle {
                    id: row
                    required property var modelData
                    objectName: "modeRow"
                    width: modeCol.width; height: 24
                    color: rowArea.containsMouse ? Theme.hover : "transparent"
                    Text {
                        anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
                        text: row.modelData[0]
                        color: row.modelData[0] === b.choice ? Theme.accent : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                    }
                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { b.popupOpen = false; b.shell.invoke(row.modelData[1], -1) }
                    }
                }
            }
        }
    }
    Timer {
        id: closer
        interval: 250
        onTriggered: if (!area.containsMouse && !modeHover.hovered) b.popupOpen = false
    }
    Connections {
        target: area
        function onContainsMouseChanged() { if (b.popupOpen && !area.containsMouse) closer.restart() }
    }
    Connections {
        target: modeHover
        function onHoveredChanged() { if (b.popupOpen && !modeHover.hovered) closer.restart() }
    }
    Tip { text: b.tipText; shown: b.hot }
}
