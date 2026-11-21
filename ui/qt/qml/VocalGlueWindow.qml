// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Vocal Glue window (ai.vocal_glue, ADR-0312 Seat, ADR-0313 Harmony,
// docs/design/vocal-glue-window.md): two tabs, Harmony first. The window
// draws what VocalGlueController reports; it keeps no state of its own beyond
// what is open and which tab shows. Opened from a track's insert menu; it
// never replaces the insert panel. While a job runs only Cancel works and the
// window does not close. Switching tabs does not stop a job.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var vg: controller
    readonly property bool busy: vg.seat.enabled.stop || vg.harmony.enabled.cancel
    // 0 Harmony, 1 Seat.
    property int tab: 0
    // "reference" or "mix": which file the path field is asking for.
    property string asking: ""
    signal insertPanelRequested(int track, int slot)
    objectName: "vocalGlueWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show(track) {
        vg.open(track)
        tab = 0
        asking = ""
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (busy) return
        visible = false
    }
    function submitPath() {
        const p = pathField.text.trim()
        if (p.length === 0) return
        if (asking === "reference") vg.loadReference(p)
        else if (asking === "mix") vg.chooseMix(p)
        asking = ""
        pathField.text = ""
    }

    Keys.onEscapePressed: if (busy) vg.cancel(); else close()
    Keys.onReturnPressed: {
        if (tab === 0 && vg.harmony.enabled.render) vg.render()
        else if (tab === 1 && vg.seat.enabled.analyse) vg.analyse()
    }
    Shortcut { sequence: "Ctrl+1"; enabled: win.visible; onActivated: win.tab = 0 }
    Shortcut { sequence: "Ctrl+2"; enabled: win.visible; onActivated: win.tab = 1 }

    MouseArea { anchors.fill: parent }
    DropArea {
        anchors.fill: parent
        onDropped: (d) => { if (d.hasUrls && d.urls.length > 0 && win.tab === 1) win.vg.loadReference(d.urls[0].toString()) }
    }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 760)
        height: Math.min(parent.height - 2 * Theme.space4, 840)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Item {  // header
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 36
            Text {
                objectName: "vgTitle"
                anchors { left: parent.left; right: headerButtons.left; verticalCenter: parent.verticalCenter }
                elide: Text.ElideMiddle
                text: win.vg.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                id: headerButtons
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton {
                    objectName: "vgHelp"
                    width: 24
                    text: "?"
                    active: helpBox.visible
                    onClicked: helpBox.visible = !helpBox.visible
                }
                SButton {
                    objectName: "vgClose"
                    width: 24
                    text: "x"
                    available: !win.busy
                    onClicked: if (available) win.close()
                }
            }
        }
        Rectangle {
            id: helpBox
            objectName: "vgHelpText"
            visible: false
            z: 5
            x: Theme.space3
            y: 38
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
                text: win.vg.helpText
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        Row {  // tabs
            id: tabs
            x: Theme.space3
            y: header.height
            height: 32
            Repeater {
                model: ["Harmony", "Seat"]
                Item {
                    required property string modelData
                    required property int index
                    width: 96
                    height: 32
                    objectName: "vgTab_" + modelData
                    Text {
                        anchors.centerIn: parent
                        text: parent.modelData
                        color: win.tab === parent.index ? Theme.text : Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    Rectangle {
                        visible: win.tab === parent.index
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                        height: 2
                        color: Theme.accent
                    }
                    MouseArea { anchors.fill: parent; onClicked: win.tab = parent.index }
                }
            }
        }

        Rectangle {  // the path field: the appliance has no file manager
            id: pathBox
            visible: win.asking.length > 0
            x: Theme.space3
            y: tabs.y + tabs.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            height: visible ? 28 : 0
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.accent
            TextInput {
                id: pathField
                objectName: "vgPathField"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                color: Theme.text
                selectByMouse: true
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                onAccepted: win.submitPath()
                onVisibleChanged: if (visible) forceActiveFocus()
            }
            Text {
                visible: pathField.text.length === 0
                anchors { fill: parent; leftMargin: Theme.space2 }
                verticalAlignment: Text.AlignVCenter
                text: win.asking === "mix" ? "Path of the mix file, then Return" : "Path of the reference file, then Return"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }

        Text {  // a refusal the operator must see: held, not the 2.5 s status line
            id: notice
            objectName: "vgNotice"
            x: Theme.space3
            y: pathBox.y + pathBox.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            visible: text.length > 0
            height: visible ? implicitHeight : 0
            wrapMode: Text.Wrap
            text: win.vg.notice
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            MouseArea { anchors.fill: parent; onClicked: win.vg.dismissNotice() }
        }

        Flickable {
            id: body
            objectName: "vgBody"
            x: Theme.space3
            y: notice.y + notice.height + Theme.space2
            width: parent.width - 2 * Theme.space3
            height: footer.y - y - Theme.space2
            contentWidth: width
            contentHeight: win.tab === 0 ? harmony.implicitHeight : seat.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            VocalGlueHarmony {
                id: harmony
                visible: win.tab === 0
                width: body.width
                vg: win.vg
                onAskPath: (kind) => win.asking = kind
            }
            VocalGlueSeat {
                id: seat
                visible: win.tab === 1
                width: body.width
                vg: win.vg
                popupParent: sheet
                onAskPath: (kind) => win.asking = kind
            }
        }

        Item {  // footer
            id: footer
            x: Theme.space3
            y: parent.height - height - Theme.space2
            width: parent.width - 2 * Theme.space3
            height: 40
            Text {
                objectName: "vgAbNote"
                visible: win.tab === 1 && win.vg.seat.groups.length > 0
                anchors { left: parent.left; right: buttons.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
                elide: Text.ElideRight
                text: win.vg.seat.abNote
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                MouseArea { id: abArea; anchors.fill: parent; hoverEnabled: true }
                Tip { text: win.vg.seat.abNote; shown: abArea.containsMouse }
            }
            Row {
                id: buttons
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space2
                SButton {
                    objectName: "vgOpenInserts"
                    visible: win.tab === 1 && win.vg.seat.enabled.openInsertPanel
                    height: 32
                    text: "Open insert panel"
                    onClicked: {
                        win.insertPanelRequested(win.vg.track, win.vg.firstSlot)
                        win.close()
                    }
                }
                SButton {
                    objectName: "vgCancel"
                    height: 32; width: 88
                    text: (win.tab === 1 ? win.vg.seat.enabled.close : win.vg.harmony.enabled.openFolder) ? "Close" : "Cancel"
                    available: !win.busy
                    onClicked: if (available) win.close()
                }
                SButton {
                    objectName: "vgApply"
                    height: 32; width: 104
                    visible: win.tab === 1 && !win.vg.seat.enabled.close
                    text: win.vg.seat.applyLabel
                    active: win.vg.seat.enabled.apply
                    available: win.vg.seat.enabled.apply
                    onClicked: if (available) win.vg.apply()
                }
            }
        }
    }
}
