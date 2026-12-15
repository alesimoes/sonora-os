// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Guitar Layer window (ADR-0381, docs/design/guitar-layer.md): the note
// lane over the guitar, the shape panel, and Analyze / Render / Undo. It draws
// what GuitarLayerController reports and keeps no state beyond whether it is
// open. Opened from a strip's insert menu. While a run goes only Stop works
// and the window does not close; Escape stops it, clears a selection, or
// closes.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var gl: controller
    readonly property var v: gl.view
    objectName: "guitarLayerWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show(strip) {
        gl.open(strip)
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (v.canStop) return
        visible = false
    }

    Keys.onPressed: (e) => {
        const ctrl = (e.modifiers & Qt.ControlModifier) !== 0
        let acted = false
        if (e.key === Qt.Key_M) acted = gl.key("mute")
        else if (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace) acted = gl.key("delete")
        else if (e.key === Qt.Key_Up) acted = gl.key("up")
        else if (e.key === Qt.Key_Down) acted = gl.key("down")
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
                anchors.verticalCenter: parent.verticalCenter
                text: win.v.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "guitarLayerClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 24
                text: "x"
                available: !win.v.canStop
                onClicked: win.close()
            }
        }

        GuitarLayerLane {
            id: lane
            objectName: "guitarLayerLane"
            anchors { top: header.bottom; left: parent.left; right: shape.left; bottom: footer.top
                      margins: Theme.space3 }
            controller: win.gl
        }

        GuitarLayerShape {
            id: shape
            objectName: "guitarLayerShape"
            anchors { top: header.bottom; right: parent.right; bottom: footer.top; margins: Theme.space3 }
            width: 260
            controller: win.gl
        }

        Item {
            id: footer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.space3 }
            height: notice.visible ? 64 : 32
            Row {
                id: buttons
                spacing: Theme.space2
                SButton {
                    objectName: "guitarLayerAnalyze"
                    width: 96
                    text: win.v.canStop && win.v.state === "analyzing" ? "Stop" : "Analyze"
                    available: win.v.canAnalyze || (win.v.canStop && win.v.state === "analyzing")
                    onClicked: win.v.canStop ? win.gl.stop() : win.gl.analyze()
                }
                SButton {
                    objectName: "guitarLayerAudition"
                    width: 96
                    text: "Audition"
                    available: false
                    tip: "Audition needs the preview player, which this build does not wire yet."
                }
                SButton {
                    objectName: "guitarLayerRender"
                    width: 96
                    text: win.v.canStop && win.v.state === "rendering" ? "Stop" : "Render"
                    available: win.v.canRender || (win.v.canStop && win.v.state === "rendering")
                    onClicked: win.v.canStop ? win.gl.stop() : win.gl.render()
                }
                SButton {
                    objectName: "guitarLayerUndo"
                    width: 72
                    text: "Undo"
                    available: win.v.canUndo
                    onClicked: win.gl.undo()
                }
            }
            Text {
                objectName: "guitarLayerStatus"
                anchors { left: buttons.right; leftMargin: Theme.space3; right: parent.right
                          verticalCenter: buttons.verticalCenter }
                elide: Text.ElideRight
                text: win.v.status
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Rectangle {
                id: notice
                objectName: "guitarLayerNotice"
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
                    objectName: "guitarLayerDismiss"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: 24
                    text: "x"
                    onClicked: win.gl.dismissNotice()
                }
            }
        }
    }
}
