// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum window (ADR-0325, docs/design/tone-match-drum.md): a
// reference region, the owner's source, the case and isolation, the hits,
// a report of the features, the Shape, Timbre and reserved Voice stages,
// A/B and Apply. The window draws what ToneMatchDrumController reports and
// keeps no state of its own beyond what is open. Opened from a track's insert
// menu; it never replaces the insert panel. While a match runs only Stop works
// and the window does not close.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var tm: controller
    readonly property var v: tm.view
    readonly property var en: v.enabled
    signal insertPanelRequested(int track, int slot)
    objectName: "toneMatchDrumWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show(track) {
        tm.open(track)
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (en.stop) return
        visible = false
    }

    Keys.onEscapePressed: if (en.stop) tm.stop(); else close()
    Keys.onReturnPressed: if (en.match) tm.match()

    MouseArea { anchors.fill: parent }
    DropArea {
        anchors.fill: parent
        onDropped: (d) => { if (d.hasUrls && d.urls.length > 0) win.tm.loadReference(d.urls[0].toString()) }
    }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 760)
        height: Math.min(parent.height - 2 * Theme.space4, 920)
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
                objectName: "drumTitle"
                anchors.verticalCenter: parent.verticalCenter
                text: win.v.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton {
                    objectName: "drumHelp"
                    width: 24
                    text: "?"
                    active: helpBox.visible
                    onClicked: helpBox.visible = !helpBox.visible
                }
                SButton {
                    objectName: "drumClose"
                    width: 24
                    text: "x"
                    available: !win.en.stop
                    onClicked: if (available) win.close()
                }
            }
        }
        Rectangle {
            id: helpBox
            objectName: "drumHelpText"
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
                text: win.tm.helpText
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        Column {  // the fixed top: reference, then the choices
            id: top
            x: Theme.space3
            y: header.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            spacing: Theme.space2
            ToneMatchDrumReference { id: reference; width: parent.width; tm: win.tm }
            ToneMatchDrumSetup {
                width: parent.width
                tm: win.tm
                onAskPath: (kind) => reference.ask(kind)
            }
        }

        Text {  // a refusal the operator must see: held, not the 2.5 s status line
            id: notice
            objectName: "drumNotice"
            x: Theme.space3
            y: top.y + top.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            visible: text.length > 0
            height: visible ? implicitHeight : 0
            wrapMode: Text.Wrap
            text: win.tm.notice
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            MouseArea { anchors.fill: parent; onClicked: win.tm.dismissNotice() }
        }

        Flickable {
            id: results
            objectName: "drumResults"
            x: Theme.space3
            y: notice.y + notice.height + Theme.space2
            width: parent.width - 2 * Theme.space3
            height: Math.max(0, footer.y - y - Theme.space2)
            contentWidth: width
            contentHeight: resultColumn.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: resultColumn
                width: results.width
                spacing: Theme.space3
                ToneMatchDrumReport { width: parent.width; tm: win.tm }
                ToneMatchDrumStages { width: parent.width; tm: win.tm; popupParent: sheet }
            }
        }

        Column {  // footer: A/B and Apply
            id: footer
            x: Theme.space3
            y: parent.height - height - Theme.space2
            width: parent.width - 2 * Theme.space3
            spacing: Theme.space1

            Item {  // A/B and its loudness
                width: parent.width
                height: 28
                Row {
                    id: abRow
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.space2
                    Repeater {
                        model: [ { id: "reference", label: "Reference" }, { id: "mine", label: "Mine" },
                                 { id: "native", label: "Native chain" } ]
                        SButton {
                            required property var modelData
                            objectName: "drumAb_" + modelData.id
                            width: 112; height: 28
                            text: modelData.label
                            active: win.v.abChoice === modelData.id
                            available: win.en.ab
                            tip: win.v.abNote
                            onClicked: if (available) win.tm.setAb(modelData.id)
                        }
                    }
                    Row {
                        spacing: Theme.space1
                        SButton {
                            objectName: "drumHitsLoop"
                            width: 80; height: 28
                            text: "Hits"
                            active: !win.v.inContext
                            available: win.en.ab
                            tip: win.v.abNote
                            onClicked: if (available) win.tm.setInContext(false)
                        }
                        SButton {
                            objectName: "drumInContext"
                            width: 80; height: 28
                            text: "In context"
                            active: win.v.inContext
                            available: win.en.ab
                            tip: win.v.abNote
                            onClicked: if (available) win.tm.setInContext(true)
                        }
                    }
                }
                Text {
                    objectName: "drumGainText"
                    anchors { left: abRow.right; right: parent.right; verticalCenter: parent.verticalCenter
                              leftMargin: Theme.space2 }
                    text: win.v.gainText.length > 0 ? win.v.gainText : win.v.abNote
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
            Item {  // Apply
                width: parent.width
                height: 32
                Text {
                    objectName: "drumApplyNote"
                    anchors { left: parent.left; right: buttons.left; verticalCenter: parent.verticalCenter
                              rightMargin: Theme.space2 }
                    text: win.v.applyNote
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: Theme.space2
                    SButton {
                        objectName: "drumOpenInserts"
                        visible: win.en.openInsertPanel
                        height: 32
                        text: "Open insert panel"
                        onClicked: {
                            win.insertPanelRequested(win.tm.track, win.tm.appliedSlot)
                            win.close()
                        }
                    }
                    SButton {
                        objectName: "drumCancel"
                        height: 32; width: 88
                        text: win.en.close ? "Close" : "Cancel"
                        available: win.en.cancel || win.en.close
                        onClicked: if (available) win.close()
                    }
                    SButton {
                        objectName: "drumApplyNative"
                        height: 32; width: 152
                        visible: !win.en.close
                        text: "Apply native chain"
                        available: win.en.applyNative
                        onClicked: if (available) win.tm.applyNative()
                    }
                    SButton {
                        objectName: "drumApply"
                        height: 32; width: 104
                        visible: !win.en.close
                        text: "Apply"
                        active: win.en.apply
                        available: win.en.apply
                        onClicked: if (available) win.tm.apply()
                    }
                }
            }
        }
    }
}
