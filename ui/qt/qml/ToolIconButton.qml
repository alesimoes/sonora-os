// SPDX-License-Identifier: GPL-3.0-or-later
//
// One 28x28 toolbar button drawn from an SVG in ui/qt/icons. The SVGs use
// currentColor, which Qt's SVG loader draws black, so MultiEffect colours the
// rasterised image from Theme tokens (idle, hover, active). The tooltip reads
// "Name (key)" with the key of the ACTIVE profile for `command`, so a Logic
// profile shows Logic's keys. An unavailable command is dimmed but still
// clickable, so the status line can say why (as SButton does).
import QtQuick
import QtQuick.Effects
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
    // Forced by a test; the real source is the mouse.
    property bool hot: area.containsMouse
    readonly property string key: {
        const profile = shell.profileName   // re-read when the profile changes
        return showKey && command.length > 0 && profile.length > 0 ? b.pretty(shell.keyFor(command)) : ""
    }
    readonly property string tipText: key.length > 0 ? name + " (" + key + ")" : name
    signal clicked()

    function pretty(spec) {
        if (spec.length === 0) return ""
        return spec.split("+").map(p => p.length ? p.charAt(0).toUpperCase() + p.slice(1) : p).join("+")
    }

    implicitWidth: 28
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
    Image {
        id: img
        visible: false
        anchors.centerIn: parent
        width: b.iconSize; height: b.iconSize
        sourceSize: Qt.size(b.iconSize * Screen.devicePixelRatio, b.iconSize * Screen.devicePixelRatio)
        source: b.icon.length > 0 ? "../icons/" + b.icon + ".svg" : ""
    }
    MultiEffect {
        anchors.fill: img
        source: img
        colorization: 1.0
        colorizationColor: b.active ? b.activeColour : (b.hot ? Theme.text : Theme.textSecondary)
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: { if (b.command.length > 0) b.shell.invoke(b.command, -1); b.clicked() }
    }
    Tip { text: b.tipText; shown: b.hot }
}
