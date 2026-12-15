// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Guitar Rebuild window (ADR-0379, docs/design/guitar-rebuild.md): a
// reference and its region, the guitar bus, Analyse, then the proposal with
// every value, Apply as one undo step and Undo. It draws what
// GuitarRebuildController reports and keeps no state beyond whether it is
// open. Opened from a strip's insert menu. While a run goes only Stop works
// and the window does not close; Escape stops it, otherwise closes.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var gr: controller
    readonly property var v: gr.view
    readonly property var en: v.enabled
    readonly property var lb: gr.labels
    objectName: "guitarRebuildWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show(strip) {
        gr.open(strip)
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (en.stop) return
        visible = false
    }

    Keys.onEscapePressed: if (en.stop) gr.stop(); else close()
    Keys.onReturnPressed: if (en.analyse) gr.analyse()

    MouseArea { anchors.fill: parent }
    DropArea {
        anchors.fill: parent
        onDropped: (d) => { if (d.hasUrls && d.urls.length > 0) win.gr.loadReference(d.urls[0].toString()) }
    }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 760)
        height: Math.min(parent.height - 2 * Theme.space4, 880)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Item {
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 36
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: win.lb.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton {
                    objectName: "guitarHelp"
                    width: 24
                    text: "?"
                    tip: win.lb.helpTip
                    active: helpBox.visible
                    onClicked: helpBox.visible = !helpBox.visible
                }
                SButton {
                    objectName: "guitarClose"
                    width: 24
                    text: "x"
                    available: win.en.close
                    onClicked: if (available) win.close()
                }
            }
        }
        Rectangle {
            id: helpBox
            objectName: "guitarHelpText"
            visible: false
            z: 5
            x: Theme.space3; y: 38
            width: parent.width - 2 * Theme.space3
            height: helpText.implicitHeight + 2 * Theme.space2
            radius: Theme.radiusSmall
            color: Theme.raised
            border.color: Theme.borderStrong
            Text {
                id: helpText
                x: Theme.space2; y: Theme.space2
                width: parent.width - 2 * Theme.space2
                wrapMode: Text.Wrap
                text: win.v.help
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        Column {  // the fixed part: reference, source, status
            id: top
            x: Theme.space3
            y: header.height
            width: parent.width - 2 * Theme.space3
            spacing: Theme.space2
            GuitarRebuildReference { width: parent.width; gr: win.gr }
            Text {
                objectName: "guitarStatus"
                width: parent.width
                text: win.v.status
                wrapMode: Text.Wrap
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }

        Flickable {
            id: scroller
            objectName: "guitarScroll"
            x: Theme.space3
            y: top.y + top.height + Theme.space2
            width: parent.width - 2 * Theme.space3
            height: footer.y - y - Theme.space2
            contentWidth: width
            contentHeight: results.height
            clip: true
            visible: win.v.hasResult
            GuitarRebuildResults { id: results; width: scroller.width; gr: win.gr }
        }

        Rectangle {  // a refusal the operator must see: held until dismissed
            id: notice
            objectName: "guitarNotice"
            visible: win.gr.notice.length > 0
            anchors { left: parent.left; right: parent.right; bottom: footer.top; margins: Theme.space3 }
            height: visible ? noticeText.implicitHeight + 2 * Theme.space2 : 0
            radius: Theme.radiusSmall
            color: Theme.raised
            border.color: Theme.caution
            Text {
                id: noticeText
                anchors { fill: parent; margins: Theme.space2; rightMargin: 28 }
                text: win.gr.notice
                wrapMode: Text.Wrap
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            SButton {
                anchors { right: parent.right; top: parent.top; margins: 2 }
                width: 24
                text: "x"
                onClicked: win.gr.dismissNotice()
            }
        }

        Item {
            id: footer
            x: Theme.space3
            y: parent.height - height - Theme.space2
            width: parent.width - 2 * Theme.space3
            height: 40
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space2
                SButton {
                    objectName: "guitarUndo"
                    width: 88; height: 32
                    text: win.lb.undo
                    available: win.en.undo
                    onClicked: if (available) win.gr.undo()
                }
                SButton {
                    objectName: "guitarCancel"
                    width: 88; height: 32
                    text: win.v.applied ? win.lb.close : win.lb.cancel
                    available: win.en.close
                    onClicked: if (available) win.close()
                }
                SButton {
                    objectName: "guitarApply"
                    width: 176; height: 32
                    text: win.lb.apply
                    active: available
                    available: win.en.apply
                    Accessible.name: text
                    onClicked: if (available) win.gr.apply()
                }
            }
        }
    }
}
