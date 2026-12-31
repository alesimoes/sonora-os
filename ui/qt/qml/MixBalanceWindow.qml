// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance window (ai.mix_balance, ADR-0315,
// docs/design/mix-balance-window.md): a target, the tracks in scope with the
// leader star, a balance report with verdict chips, the masking pairs, and a
// proposal of ordinary eq and multiband inserts whose every value is editable
// inside its hard limit; A/B and Apply (one undo step per scope). The window
// draws what MixBalanceController reports and keeps no state of its own
// beyond what is open. Opened from the Mix window; it never replaces the
// insert panel. While a search runs only Stop works and the window does not
// close.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var mb: controller
    readonly property var v: mb.view
    readonly property var en: v.enabled
    signal insertPanelRequested(int track, int slot)
    objectName: "mixBalanceWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show() {
        mb.open()
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (en.stop) return
        visible = false
    }

    Keys.onEscapePressed: if (en.stop) mb.stop(); else close()
    Keys.onReturnPressed: if (en.analyse) mb.analyse()

    MouseArea { anchors.fill: parent }
    DropArea {
        anchors.fill: parent
        onDropped: (d) => { if (d.hasUrls && d.urls.length > 0) win.mb.loadReference(d.urls[0].toString()) }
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

        Item {  // header
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 36
            Text {
                id: title
                anchors.verticalCenter: parent.verticalCenter
                text: "Mix Balance"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Text {
                anchors { left: title.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                text: "analysis + optimisation"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton {
                    objectName: "mixHelp"
                    width: 24
                    text: "?"
                    active: helpBox.visible
                    onClicked: helpBox.visible = !helpBox.visible
                }
                SButton {
                    objectName: "mixClose"
                    width: 24
                    text: "x"
                    available: !win.en.stop
                    onClicked: if (available) win.close()
                }
            }
        }
        Rectangle {
            id: helpBox
            objectName: "mixHelpText"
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
                text: win.mb.helpText
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        Flickable {
            id: scroller
            objectName: "mixScroll"
            x: Theme.space3
            y: header.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            height: footer.y - y - Theme.space2
            contentWidth: width
            contentHeight: column.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: column
                width: scroller.width
                spacing: Theme.space2

                MixBalanceTarget {
                    width: parent.width
                    mb: win.mb
                    popupParent: sheet
                }
                Text {  // a refusal the operator must see: held, not the 2.5 s status line
                    objectName: "mixNotice"
                    width: parent.width
                    visible: text.length > 0
                    height: visible ? implicitHeight : 0
                    wrapMode: Text.Wrap
                    text: win.mb.notice
                    color: Theme.caution
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    MouseArea { anchors.fill: parent; onClicked: win.mb.dismissNotice() }
                }
                MixBalanceReport {
                    width: parent.width
                    mb: win.mb
                }
                MixBalanceLevels {
                    width: parent.width
                    mb: win.mb
                }
                MixBalanceCards {
                    width: parent.width
                    mb: win.mb
                    popupParent: sheet
                }
            }
        }

        Item {  // footer
            id: footer
            x: Theme.space3
            y: parent.height - height - Theme.space2
            width: parent.width - 2 * Theme.space3
            height: 60
            Text {
                objectName: "mixGainText"
                width: parent.width
                height: 16
                elide: Text.ElideRight
                text: win.v.gainText.length > 0 ? win.v.gainText : win.v.abNote
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                id: abRow
                y: 20
                height: 28
                visible: win.v.cards.length > 0
                SButton {
                    objectName: "mixAbWithout"
                    width: 104; height: 28
                    // Drawn only when there is a preview render to switch to (en.ab).
                    visible: win.en.ab
                    text: "Without"
                    active: !win.v.abWith
                    available: win.en.ab
                    tip: win.v.abNote
                    onClicked: if (available) win.mb.setAbWith(false)
                }
                SButton {
                    objectName: "mixAbWith"
                    width: 104; height: 28
                    // Drawn only when there is a preview render to switch to (en.ab).
                    visible: win.en.ab
                    text: "With proposal"
                    active: win.v.abWith
                    available: win.en.ab
                    tip: win.v.abNote
                    onClicked: if (available) win.mb.setAbWith(true)
                }
            }
            Row {
                id: scopeRow
                anchors { left: abRow.right; leftMargin: Theme.space3 }
                y: 20
                visible: (win.v.cards.length > 0 || win.v.levels.length > 0) && !win.en.close
                Repeater {
                    model: [{ word: "all", label: "All" }, { word: "bus", label: "Bus" }, { word: "tracks", label: "Tracks" },
                            { word: "levels", label: "Faders" }]
                    SButton {
                        required property var modelData
                        objectName: "mixScope_" + modelData.word
                        width: 64; height: 28
                        text: modelData.label
                        active: win.v.applyScope === modelData.word
                        onClicked: win.mb.setApplyScope(modelData.word)
                    }
                }
            }
            Row {
                anchors { right: parent.right; bottom: parent.bottom }
                spacing: Theme.space2
                SButton {
                    objectName: "mixRestoreFaders"
                    visible: win.v.canRestoreFaders === true
                    height: 32
                    text: "Put faders back"
                    onClicked: win.mb.restoreFaders()
                }
                SButton {
                    objectName: "mixOpenInserts"
                    visible: win.v.insertsApplied === true
                    height: 32
                    text: "Open insert panel"
                    onClicked: {
                        win.insertPanelRequested(win.mb.appliedTrack, win.mb.appliedSlot)
                        win.close()
                    }
                }
                SButton {
                    objectName: "mixCancel"
                    height: 32; width: 88
                    text: win.en.close ? "Close" : "Cancel"
                    available: win.en.cancel || win.en.close
                    onClicked: if (available) win.close()
                }
                SButton {
                    objectName: "mixApply"
                    height: 32; width: 104
                    visible: !win.en.close
                    primary: true
                    text: "Apply"
                    active: win.en.apply
                    available: win.en.apply
                    onClicked: if (available) win.mb.apply()
                }
            }
        }
    }
}
