// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root's note map (ADR-0413): pick the clean DI, Analyze, correct the notes,
// Apply to Track. The lane is AS Guitar Layer's; a double-click in a hole adds a
// note. It draws what RootMapController reports and keeps no state beyond
// whether it is open.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var gl: controller
    readonly property var v: gl.view
    objectName: "rootMapWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show(track, slot) {
        gl.open(track, slot)
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (!v.canStop) visible = false
    }

    Keys.onPressed: (e) => {
        const ctrl = (e.modifiers & Qt.ControlModifier) !== 0
        const shift = (e.modifiers & Qt.ShiftModifier) !== 0
        let acted = false
        if (e.key === Qt.Key_M) acted = gl.key("mute")
        else if (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace) acted = gl.key("delete")
        else if (e.key === Qt.Key_Up) acted = gl.key(shift ? "octaveUp" : "up")
        else if (e.key === Qt.Key_Down) acted = gl.key(shift ? "octaveDown" : "down")
        else if (ctrl && e.key === Qt.Key_A) acted = gl.key("selectAll")
        else if (e.key === Qt.Key_Escape) {
            if (v.canStop) gl.stop()
            else if (!gl.key("escape")) win.close()
            acted = true
        }
        e.accepted = acted
    }

    MouseArea { anchors.fill: parent }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.max(Math.min(parent.width - 2 * Theme.space4, 1280), Math.min(parent.width, 960))
        height: Math.max(Math.min(parent.height - 2 * Theme.space4, 720), Math.min(parent.height, 560))
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent; onClicked: win.forceActiveFocus() }

        Item {
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 36
            Text {
                objectName: "rootMapTitle"
                anchors { left: parent.left; right: closeButton.left; rightMargin: Theme.space2
                          verticalCenter: parent.verticalCenter }
                elide: Text.ElideRight
                text: win.v.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                id: closeButton
                objectName: "rootMapClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 24
                text: "x"
                available: !win.v.canStop
                onClicked: win.close()
            }
        }

        // Step one: what to listen to.
        Item {
            id: sourceRow
            anchors { top: header.bottom; left: parent.left; right: parent.right; margins: Theme.space3 }
            height: 26
            Text {
                id: sourceLabel
                anchors.verticalCenter: parent.verticalCenter
                text: "Clean DI track"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            ChoiceDropDown {
                id: source
                objectName: "rootMapSource"
                anchors { left: sourceLabel.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                width: 260
                key: "rootMapSource"
                labels: win.v.sources
                current: win.v.source
                popupParent: sheet
                altResets: false
                onPicked: (i) => win.gl.pickSource(i)
            }
            SButton {
                id: analyze
                objectName: "rootMapAnalyze"
                anchors { left: source.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                width: 96
                text: win.v.canStop ? "Stop" : "Analyze"
                available: win.v.canAnalyze || win.v.canStop
                onClicked: win.v.canStop ? win.gl.stop() : win.gl.analyze()
            }
            Text {
                objectName: "rootMapHint"
                anchors { left: analyze.right; leftMargin: Theme.space3; right: parent.right
                          verticalCenter: parent.verticalCenter }
                elide: Text.ElideRight
                text: "Double-click adds a note. Drag an edge to move it."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        GuitarLayerLane {
            objectName: "rootMapLane"
            anchors { top: sourceRow.bottom; left: parent.left; right: parent.right; bottom: footer.top
                      margins: Theme.space3 }
            controller: win.gl
        }

        Item {
            id: footer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.space3 }
            height: notice.visible ? 64 : 32
            Row {
                id: buttons
                spacing: Theme.space2
                Repeater {
                    model: [{ name: "Mute", act: "mute", w: 64 }, { name: "Delete", act: "delete", w: 64 },
                            { name: "Octave -", act: "octaveDown", w: 80 }, { name: "Octave +", act: "octaveUp", w: 80 }]
                    SButton {
                        required property var modelData
                        objectName: "rootMap_" + modelData.act
                        width: modelData.w
                        text: modelData.name
                        available: win.v.canEdit
                        onClicked: win.gl.key(modelData.act)
                    }
                }
            }
            Text {
                objectName: "rootMapStatus"
                anchors { left: buttons.right; leftMargin: Theme.space3; right: applyButton.left; rightMargin: Theme.space3
                          verticalCenter: buttons.verticalCenter }
                elide: Text.ElideRight
                text: win.v.status
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            SButton {
                id: applyButton
                objectName: "rootMapApply"
                anchors { right: parent.right; verticalCenter: buttons.verticalCenter }
                width: 128
                primary: true
                text: "Apply to Track"
                active: win.v.canApply
                available: win.v.canApply
                onClicked: win.gl.apply()
            }
            Rectangle {
                id: notice
                objectName: "rootMapNotice"
                visible: win.v.notice.length > 0
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: 28
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.caution
                Text {
                    anchors { left: parent.left; leftMargin: Theme.space2; right: dismiss.left
                              verticalCenter: parent.verticalCenter }
                    elide: Text.ElideRight
                    text: win.v.notice
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                SButton {
                    id: dismiss
                    objectName: "rootMapDismiss"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: 24
                    text: "x"
                    onClicked: win.gl.dismissNotice()
                }
            }
        }
    }
}
