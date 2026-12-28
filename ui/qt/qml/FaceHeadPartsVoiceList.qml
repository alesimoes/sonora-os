// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Amp's VOICE as a list, on the plain panel and on the head shelf: fourteen
// names crowd a dial. Two columns, so all of them show without scrolling. A click
// opens it; Up, Down and the wheel step; Alt-click is the default.
import QtQuick
import Sonora

Item {
    id: list
    required property FaceBridge face
    property string param: "voice"
    // What each step is called, in order.
    property var names: []
    // Where the open list is drawn: an item that does not clip it.
    property Item popupParent: null
    property bool open: false
    readonly property int current: face.now(param).step

    objectName: "faceSelector_" + param
    implicitWidth: 132
    implicitHeight: 26
    visible: face.has(param)
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: face.spec(param).name
    Accessible.description: face.now(param).text

    function go(by) {
        const next = Math.max(0, Math.min(names.length - 1, current + by))
        if (next !== current) face.pick(param, next)
    }
    function choose(index, modifiers) {
        open = false
        if (modifiers & Qt.AltModifier) face.reset(param)
        else face.pick(param, index)
    }
    function place() {
        const p = list.mapToItem(layer, 0, 0)
        sheet.x = Math.max(2, Math.min(p.x, layer.width - sheet.width - 2))
        const below = p.y + list.height + 2
        sheet.y = below + sheet.height <= layer.height ? below : Math.max(2, p.y - 2 - sheet.height)
    }
    onOpenChanged: if (open) place()
    Keys.onUpPressed: go(-1)
    Keys.onDownPressed: go(1)
    Keys.onSpacePressed: open = !open
    Keys.onEscapePressed: open = false

    Rectangle {
        anchors.fill: parent
        radius: 4
        color: "#141519"
        border.color: list.open || list.activeFocus ? "#5aa9e6" : "#4a4d55"
        Text {
            objectName: "choicebox_label_" + list.param
            anchors { left: parent.left; leftMargin: 8; right: chevron.left; verticalCenter: parent.verticalCenter }
            elide: Text.ElideRight
            text: list.current >= 0 && list.current < list.names.length ? list.names[list.current] : ""
            color: "#d7d9de"
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.DemiBold }
        }
        Icon {
            id: chevron
            anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
            width: 16; height: 16
            name: "chevron-down"
            color: "#5aa9e6"
        }
    }
    MouseArea {
        objectName: "faceVoiceListArea"
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => {
            list.forceActiveFocus()
            if (m.modifiers & Qt.AltModifier) list.face.reset(list.param)
            else list.open = !list.open
        }
        onWheel: (w) => {
            if (list.face.wheelEnabled) list.go(w.angleDelta.y > 0 ? -1 : 1)
            else w.accepted = false
        }
    }

    Item {
        id: layer
        parent: list.popupParent !== null ? list.popupParent : list
        anchors.fill: parent
        visible: list.open
        z: 50
        // Outside the list: a click closes it and goes no further.
        MouseArea { anchors.fill: parent; onClicked: list.open = false }
        Rectangle {
            id: sheet
            width: rows.width + 2
            height: rows.height + 2
            radius: Theme.radius
            color: Theme.raised
            border.color: Theme.borderStrong
            MouseArea { anchors.fill: parent }
            Grid {
                id: rows
                x: 1; y: 1
                rows: Math.ceil(list.names.length / 2)
                flow: Grid.TopToBottom
                Repeater {
                    model: list.names
                    Rectangle {
                        id: row
                        required property int index
                        required property var modelData
                        objectName: "choiceitem_" + list.param + "_" + index
                        width: 112; height: 24
                        color: list.current === index ? Theme.accent : area.containsMouse ? Theme.hover : "transparent"
                        Text {
                            anchors { left: parent.left; leftMargin: 8; right: parent.right; verticalCenter: parent.verticalCenter }
                            elide: Text.ElideRight
                            text: row.modelData
                            color: list.current === row.index ? Theme.textOnAccent : Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                        MouseArea {
                            id: area
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: (m) => list.choose(row.index, m.modifiers)
                        }
                    }
                }
            }
        }
    }
}
