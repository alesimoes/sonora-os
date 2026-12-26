// SPDX-License-Identifier: GPL-3.0-or-later
//
// Many choices as one field showing the current label (ADR-0304). A click
// opens the list of every value over the panel (so the scrolling area does not
// clip it); Up and Down keys and the mouse wheel step the value without opening
// it. Alt-click is the default value, as on every control of the panel.
import QtQuick
import Sonora

Item {
    id: dd
    property string key
    property var labels: []
    property int current: -1
    // Where the list is drawn: an item that is not clipped. Without one, here.
    property Item popupParent: null
    property bool open: false
    // Per-row objectName; a missing entry is "choiceitem_<key>_<index>".
    property var itemNames: []
    // Rows drawn dimmed and skipped by the arrow keys. A click still picks one,
    // as an unavailable SButton does, so the owner can say why not.
    property var unavailable: []
    // The field's words when they are not just the current label.
    property string shownText: ""
    // Off inside a scrolling panel: the wheel scrolls, it does not change values.
    property bool wheelSteps: true
    property bool altResets: true
    signal picked(int index)
    signal reset()

    implicitHeight: 26
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: key

    function step(by) {
        for (let next = current + by; next >= 0 && next < labels.length; next += by) {
            if (unavailable[next] !== true) {
                picked(next)
                return
            }
        }
    }
    function choose(index, modifiers) {
        open = false
        if (altResets && (modifiers & Qt.AltModifier)) reset()
        else picked(index)
    }
    function place() {
        const p = dd.mapToItem(layer, 0, 0)
        const want = rows.implicitHeight + 2
        const below = layer.height - (p.y + dd.height) - Theme.space2
        const above = p.y - Theme.space2
        list.x = Math.max(Theme.space2, Math.min(p.x, layer.width - list.width - Theme.space2))
        if (want <= below || below >= above) {
            list.height = Math.min(want, below)
            list.y = p.y + dd.height + 2
        } else {
            list.height = Math.min(want, above)
            list.y = p.y - 2 - list.height
        }
    }
    onOpenChanged: if (open) place()
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
    Keys.onEscapePressed: open = false

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: dd.open || fieldArea.containsMouse ? Theme.hover : Theme.sunken
        border.color: dd.open || dd.activeFocus ? Theme.accent : Theme.borderSubtle
        Text {
            objectName: "choicebox_label_" + dd.key
            anchors { left: parent.left; leftMargin: Theme.space2; right: chevron.left; verticalCenter: parent.verticalCenter }
            elide: Text.ElideRight
            text: dd.shownText !== "" ? dd.shownText
                  : dd.current >= 0 && dd.current < dd.labels.length ? dd.labels[dd.current] : ""
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        Icon {
            id: chevron
            anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
            width: 16; height: 16
            name: "chevron-down"
            color: Theme.textSecondary
        }
    }
    MouseArea {
        id: fieldArea
        anchors.fill: parent
        hoverEnabled: true
        onClicked: (m) => {
            dd.forceActiveFocus()
            if (dd.altResets && (m.modifiers & Qt.AltModifier)) dd.reset()
            else dd.open = !dd.open
        }
        onWheel: (w) => {
            if (dd.wheelSteps) dd.step(w.angleDelta.y > 0 ? -1 : 1)
            else w.accepted = false
        }
    }

    Item {
        id: layer
        parent: dd.popupParent !== null ? dd.popupParent : dd
        anchors.fill: parent
        visible: dd.open
        z: 50
        // Outside the list: a click closes it and goes no further.
        MouseArea { anchors.fill: parent; onClicked: dd.open = false }
        Rectangle {
            id: list
            width: Math.max(dd.width, 120)
            radius: Theme.radius
            color: Theme.raised
            border.color: Theme.borderStrong
            clip: true
            MouseArea { anchors.fill: parent }
            Flickable {
                anchors { fill: parent; margins: 1 }
                contentHeight: rows.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: rows
                    width: parent.width
                    Repeater {
                        model: dd.labels
                        Rectangle {
                            id: row
                            required property int index
                            required property string modelData
                            objectName: dd.itemNames[index] || "choiceitem_" + dd.key + "_" + index
                            readonly property string text: modelData
                            readonly property bool available: dd.unavailable[index] !== true
                            readonly property bool active: dd.current === index
                            signal clicked(var mouse)
                            onClicked: (mouse) => dd.choose(index, mouse ? mouse.modifiers : 0)
                            opacity: available ? 1.0 : 0.45
                            width: rows.width
                            height: 24
                            color: dd.current === index ? Theme.accent : rowArea.containsMouse ? Theme.hover : "transparent"
                            Text {
                                anchors { left: parent.left; leftMargin: Theme.space2; right: parent.right; verticalCenter: parent.verticalCenter }
                                elide: Text.ElideRight
                                text: row.modelData
                                color: dd.current === row.index ? Theme.textOnAccent : Theme.text
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                            }
                            MouseArea {
                                id: rowArea
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: (m) => row.clicked(m)
                            }
                        }
                    }
                }
            }
        }
    }
}
