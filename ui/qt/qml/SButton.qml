// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one button. States (brain/specs/ui-design.md, "Component states"):
// rest, hover, active (lit in its meaning colour, dark text), and
// unavailable (the command is not in this build: dimmed, still clickable,
// so the status line can say why), and recessed (a state that holds the
// button out of its usual job, as solo safe holds a solo button: set into
// the panel, its label greyed; it still lights when active). Every value is
// a Theme token.
import QtQuick
import Sonora

Rectangle {
    id: b
    property string text
    property bool active: false
    property bool available: true
    property bool recessed: false
    // Moves the label sideways, to make room for a mark beside it.
    property real labelOffset: 0
    property color activeColour: Theme.accent
    // The one action a window or dialog is there for: filled green.
    property bool primary: false
    readonly property color primaryFill: area.containsMouse && available ? Qt.lighter(Theme.brand, 1.1)
                                                                         : Theme.brand
    // A kind of thing the label names (a chip): the label and the border take
    // it. Transparent: the usual colours.
    property color kindColour: "transparent"
    readonly property bool kinded: kindColour.a > 0
    property int fontPx: Theme.textSmall
    property bool bold: true
    // A menu row or a selector: the label from the left edge, elided.
    property bool alignLeft: false
    // Where a label too long for the button loses its middle or its end.
    property int elideMode: Text.ElideRight
    // A tooltip under the button while the pointer is over it; none when empty.
    property string tip
    // How long the pointer rests before the tooltip shows (ms); 0: at once.
    property int tipDelay: 0
    signal clicked(var mouse)
    // The pointer is over it: a host raises itself so the tooltip is not
    // drawn under its neighbour.
    readonly property bool hovered: area.containsMouse

    implicitWidth: Math.max(implicitHeight, label.implicitWidth + 2 * Theme.space2)
    implicitHeight: 24
    radius: Theme.radius
    color: primary ? primaryFill
                   : active ? activeColour
                  : recessed ? Theme.sunken
                  : (area.containsMouse && available ? Theme.hover : Theme.raised)
    border.color: primary ? Qt.darker(Theme.brand, 1.15) : active ? Qt.darker(activeColour, 1.15) : kinded ? Qt.darker(kindColour, 1.6) : Theme.borderSubtle
    border.width: 1
    opacity: available ? 1.0 : 0.45

    // Subtle depth: a hairline of light along the top edge.
    Rectangle {
        visible: !b.active && !b.primary && !b.recessed
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 1 }
        height: 1
        radius: b.radius
        color: Theme.highlight
    }

    Text {
        id: label
        anchors.verticalCenter: parent.verticalCenter
        anchors.horizontalCenter: b.alignLeft ? undefined : parent.horizontalCenter
        anchors.horizontalCenterOffset: b.labelOffset
        x: b.alignLeft ? Theme.space2 : 0
        width: b.alignLeft ? Math.min(implicitWidth, b.width - 2 * Theme.space2) : implicitWidth
        elide: b.alignLeft ? b.elideMode : Text.ElideNone
        text: b.text
        color: b.active || b.primary ? Theme.textOnAccent : b.recessed ? Theme.textTertiary : b.kinded ? b.kindColour : Theme.text
        font { family: Theme.fontFamily; pixelSize: b.fontPx; weight: b.bold ? Font.DemiBold : Font.Normal }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: (mouse) => b.clicked(mouse)
    }
    Tip { text: b.tip; shown: area.containsMouse; delay: b.tipDelay }
}
