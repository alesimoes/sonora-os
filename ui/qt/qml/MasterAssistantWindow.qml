// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant window (ai.master, ADR-0318,
// docs/design/master-assistant-window.md): target, scope and curve; the
// diagnosis; the always-visible cost panel; the proposed chain as four cards
// with the Insert panel's cells; A/B and Apply. The window draws what
// MasterAssistantController reports and keeps no state of its own beyond what
// is open. While an analysis runs only Stop works and the window does not
// close. It never edits a track; "fix in the mix" offers Mix Balance, which
// stays disabled until that window exists.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var ma: controller
    readonly property var v: ma.view
    readonly property var en: v.enabled
    signal insertPanelRequested(int track, int slot)
    signal mixBalanceRequested()
    objectName: "masterAssistantWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show() {
        ma.open()
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (en.stop) return
        visible = false
    }

    Connections {
        target: win.ma
        function onInsertPanelRequested(track, slot) { win.insertPanelRequested(track, slot) }
    }

    Keys.onEscapePressed: if (en.stop) ma.stop(); else close()

    MouseArea { anchors.fill: parent }
    DropArea {
        anchors.fill: parent
        onDropped: (d) => { if (d.hasUrls && d.urls.length > 0) win.ma.chooseSource(d.urls[0].toString()) }
    }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 760)
        height: Math.min(parent.height - 2 * Theme.space4, 900)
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
                text: win.ma.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton { objectName: "masterHelp"; width: 24; text: "?"; active: helpBox.visible
                          onClicked: helpBox.visible = !helpBox.visible }
                SButton { objectName: "masterClose"; width: 24; text: "x"; available: !win.en.stop
                          onClicked: if (available) win.close() }
            }
        }
        Rectangle {
            id: helpBox
            objectName: "masterHelpText"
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
                text: win.ma.helpText
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        MasterTargetBlock {
            id: target
            x: Theme.space3
            y: header.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            ma: win.ma
        }

        Text {  // a refusal the operator must see: held, not the 2.5 s status line
            id: notice
            objectName: "masterNotice"
            x: Theme.space3
            y: target.y + target.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            visible: text.length > 0
            height: visible ? implicitHeight : 0
            wrapMode: Text.Wrap
            text: win.ma.notice
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            MouseArea { anchors.fill: parent; onClicked: win.ma.dismissNotice() }
        }

        Flickable {
            id: results
            objectName: "masterResults"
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

                MasterDiagnosis {
                    visible: win.v.hasDiagnosis
                    width: parent.width
                    v: win.v
                }
                MasterCostPanel { width: parent.width; v: win.v }

                Text {
                    objectName: "masterChainTitle"
                    text: win.v.chainTitle
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                }
                Column {  // fix in the mix, in place of the chain
                    objectName: "masterFix"
                    visible: win.v.showFix
                    width: parent.width
                    spacing: 2
                    Text { text: win.v.fixTitle; color: Theme.toneBeyond
                           font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 } }
                    Text { objectName: "masterFixReason"; width: parent.width; wrapMode: Text.Wrap; text: win.v.fixReason
                           color: Theme.text; font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: "A master chain cannot take it out without harm to the rest of the mix."
                           color: Theme.text; font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
                    Repeater {
                        model: win.v.fixMore
                        Text { required property string modelData; text: "Also: " + modelData; color: Theme.textSecondary
                               font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
                    }
                    Row {
                        spacing: Theme.space2
                        SButton {
                            objectName: "masterOpenMixBalance"
                            height: 32; width: 136
                            text: "Open Mix Balance"
                            // Drawn only where the window can open Mix Balance (en.openMixBalance).
                            visible: win.en.openMixBalance
                            available: win.en.openMixBalance
                            tip: win.v.mixBalanceTip
                            onClicked: win.mixBalanceRequested()
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "This assistant never edits a track."
                               color: Theme.textSecondary; font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
                    }
                }
                Flickable {
                    width: parent.width
                    height: win.v.cards.length > 0 ? 128 : 0
                    contentWidth: cardRow.width
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Row {
                        id: cardRow
                        spacing: Theme.space2
                        Repeater {
                            model: win.v.cards
                            MasterChainCard {
                                required property var modelData
                                step: modelData
                                selected: !modelData.pruned && modelData.step === win.ma.selectedStep
                                onClicked: win.ma.selectStep(modelData.step)
                            }
                        }
                    }
                }
                Column {  // the measures, each red or amber one with its reason
                    visible: win.v.measures.length > 0
                    width: parent.width
                    spacing: 2
                    Text { text: "MEASURES"; color: Theme.textSecondary
                           font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 } }
                    Repeater {
                        model: win.v.measures
                        Column {
                            required property var modelData
                            required property int index
                            objectName: "masterMeasure_" + index
                            width: resultColumn.width
                            Row {
                                spacing: Theme.space2
                                height: 16
                                Text { width: 240; text: modelData.label; elide: Text.ElideRight; color: Theme.textSecondary
                                       font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
                                Text { text: modelData.readout; color: Theme.text
                                       font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } } }
                                MasterChip { word: modelData.chip; tone: modelData.tone; height: 16 }
                            }
                            Text { visible: modelData.note.length > 0; width: parent.width; wrapMode: Text.Wrap
                                   text: modelData.note; color: Theme.textSecondary
                                   font { family: Theme.fontFamily; pixelSize: Theme.textCaption } }
                        }
                    }
                }
                Column {
                    width: parent.width
                    visible: win.ma.sections.length > 0
                    Repeater {
                        model: win.ma.sections
                        InsertParamSection {
                            width: resultColumn.width
                            inserts: win.ma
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
                visible: win.v.cards.length > 0 && !win.v.showFix
                // Before/After are drawn only when a loudness-matched preview exists (en.ab).
                SButton { objectName: "masterAbBefore"; width: 96; height: 28; text: "Before"; visible: win.en.ab
                          active: !win.v.abAfter; available: win.en.ab; tip: win.v.abNote
                          onClicked: if (available) win.ma.setAbAfter(false) }
                SButton { objectName: "masterAbAfter"; width: 96; height: 28; text: "After"; visible: win.en.ab
                          active: win.v.abAfter; available: win.en.ab; tip: win.v.abNote
                          onClicked: if (available) win.ma.setAbAfter(true) }
                MasterChip { objectName: "masterMatched"; word: win.v.matchedBadge ? "Matched" : ""; tone: "within"
                             anchors.verticalCenter: parent.verticalCenter }
            }
            Text {
                objectName: "masterGainText"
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
                    objectName: "masterOpenStrip"
                    visible: win.en.openMasterStrip
                    height: 32
                    text: "Open Master strip"
                    onClicked: { win.ma.openMasterPanel(); win.close() }
                }
                SButton {
                    objectName: "masterCancel"
                    height: 32; width: 88
                    text: win.en.close ? "Close" : "Cancel"
                    available: win.en.cancel || win.en.close
                    onClicked: if (available) win.close()
                }
                SButton {
                    objectName: "masterApply"
                    height: 32; width: 104
                    visible: !win.en.close
                    primary: true
                    text: "Apply"
                    active: win.en.apply
                    available: win.en.apply
                    onClicked: if (available) win.ma.apply()
                }
            }
        }
    }
}
