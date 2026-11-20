// SPDX-License-Identifier: GPL-3.0-or-later
//
// A group row's small icon button (the eye, the chain): one SVG while `on`,
// another while off, and a tooltip. The off state is dimmed (textTertiary) so
// it reads at a glance; the icon is drawn from ui/qt/icons, never a font glyph.
import QtQuick
import Sonora

Item {
    id: b
    // The SVG names without the extension, and what the tooltip says.
    property string iconOn
    property string iconOff
    property string tip
    // True while the icon is the "on" one (tracks shown, group on).
    property bool on: true
    // Forced by a test; the real source is the mouse.
    property bool hot: area.containsMouse
    readonly property string iconName: on ? iconOn : iconOff
    readonly property bool iconLoaded: glyph.loaded
    signal clicked()

    implicitWidth: 18
    implicitHeight: 18
    width: implicitWidth
    height: implicitHeight
    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.onPressAction: b.clicked()

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: b.hot ? Theme.hover : "transparent"
    }
    Icon {
        id: glyph
        objectName: "icon"
        anchors.centerIn: parent
        width: 16; height: 16
        name: b.iconName
        color: !b.on ? Theme.textTertiary : (b.hot ? Theme.text : Theme.textSecondary)
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: b.clicked()
    }
    Tip { text: b.tip; shown: b.hot }
}
