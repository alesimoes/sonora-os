// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match window (ai.tone_match_plugin, ADR-0309,
// docs/design/tone-match.md): a reference region, the guitar's DI take, five
// meters that say how close the proposed chain gets, the chain itself as
// cards with the Insert panel's own cells, A/B and Apply. The window draws
// what ToneMatchController reports; it keeps no state of its own beyond
// what is open. Opened from a track's insert menu; it never replaces the
// insert panel. While a search runs only Stop works and the window does
// not close.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var tm: controller
    readonly property var v: tm.view
    readonly property var en: v.enabled
    signal insertPanelRequested(int track, int slot)
    objectName: "toneMatchWindow"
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

    Connections {
        target: win.tm
        function onInsertPanelRequested(track, slot) { win.insertPanelRequested(track, slot) }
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
                anchors.verticalCenter: parent.verticalCenter
                text: win.tm.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton {
                    objectName: "toneHelp"
                    width: 24
                    text: "?"
                    active: helpBox.visible
                    onClicked: helpBox.visible = !helpBox.visible
                }
                SButton {
                    objectName: "toneClose"
                    width: 24
                    text: "x"
                    available: !win.en.stop
                    onClicked: if (available) win.close()
                }
            }
        }
        Rectangle {
            id: helpBox
            objectName: "toneHelpText"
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

        ToneMatchReference {
            id: reference
            x: Theme.space3
            y: header.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            tm: win.tm
        }

        Text {  // a refusal the operator must see: held, not the 2.5 s status line
            id: notice
            objectName: "toneNotice"
            x: Theme.space3
            y: reference.y + reference.height + Theme.space1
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
            objectName: "toneResults"
            x: Theme.space3
            y: notice.y + notice.height + Theme.space2
            width: parent.width - 2 * Theme.space3
            height: footer.y - y - Theme.space2
            contentWidth: width
            contentHeight: resultColumn.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: resultColumn
                width: results.width
                spacing: Theme.space2

                Item {
                    visible: win.v.showProgress
                    width: parent.width
                    height: visible ? 24 : 0
                    Text {
                        id: progressText
                        objectName: "toneProgressText"
                        anchors.verticalCenter: parent.verticalCenter
                        text: win.v.progressText
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Rectangle {
                        anchors { left: progressText.right; right: parent.right; verticalCenter: parent.verticalCenter
                                  leftMargin: Theme.space2 }
                        height: 8
                        radius: 4
                        color: Theme.sunken
                        Rectangle {
                            width: win.v.budget > 0 ? parent.width * win.v.evaluation / win.v.budget : 0
                            height: parent.height
                            radius: 4
                            color: Theme.accent
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: 20
                    Text {
                        text: "MATCH"
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                    }
                    Text {
                        objectName: "toneWithinCount"
                        anchors.right: parent.right
                        text: "WITHIN " + win.v.withinCount + " / 5"
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold }
                    }
                }
                Repeater {
                    model: win.v.meters
                    ToneMatchMeterRow {
                        required property var modelData
                        width: resultColumn.width
                        meter: modelData
                    }
                }
                Text {
                    objectName: "toneChainTitle"
                    text: win.v.chainTitle
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                }
                Flickable {
                    width: parent.width
                    height: win.v.cards.length > 0 ? 112 : 0
                    contentWidth: cardRow.width
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Row {
                        id: cardRow
                        spacing: Theme.space2
                        Repeater {
                            model: win.v.cards
                            ChainStepCard {
                                required property var modelData
                                step: modelData
                                selected: !modelData.ghost && modelData.step === win.tm.selectedStep
                                onClicked: win.tm.selectStep(modelData.step)
                            }
                        }
                    }
                }
                Column {
                    width: parent.width
                    visible: win.tm.sections.length > 0
                    Repeater {
                        model: win.tm.sections
                        InsertParamSection {
                            width: resultColumn.width
                            inserts: win.tm
                            popupParent: sheet
                        }
                    }
                }
            }
        }

        Item {  // footer
            id: footer
            x: Theme.space3
            y: parent.height - height - Theme.space2
            width: parent.width - 2 * Theme.space3
            height: 40
            Row {
                id: abRow
                anchors.verticalCenter: parent.verticalCenter
                visible: win.v.cards.length > 0
                SButton {
                    objectName: "toneAbReference"
                    width: 96; height: 28
                    text: "Reference"
                    active: !win.v.abMine
                    available: win.en.ab
                    tip: win.v.abNote
                    onClicked: if (available) win.tm.setAbMine(false)
                }
                SButton {
                    objectName: "toneAbMine"
                    width: 96; height: 28
                    text: "Mine"
                    active: win.v.abMine
                    available: win.en.ab
                    tip: win.v.abNote
                    onClicked: if (available) win.tm.setAbMine(true)
                }
            }
            Text {
                objectName: "toneGainText"
                anchors { left: abRow.right; right: buttons.left; verticalCenter: parent.verticalCenter
                          leftMargin: Theme.space2; rightMargin: Theme.space2 }
                text: win.v.gainText.length > 0 ? win.v.gainText : win.v.abNote
                elide: Text.ElideRight
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                id: buttons
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space2
                SButton {
                    objectName: "toneOpenInserts"
                    visible: win.en.openInsertPanel
                    height: 32
                    text: "Open insert panel"
                    onClicked: {
                        win.insertPanelRequested(win.tm.track, win.tm.appliedSlot)
                        win.close()
                    }
                }
                SButton {
                    objectName: "toneCancel"
                    height: 32; width: 88
                    text: win.en.close ? "Close" : "Cancel"
                    available: win.en.cancel || win.en.close
                    onClicked: if (available) win.close()
                }
                SButton {
                    objectName: "toneApply"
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
