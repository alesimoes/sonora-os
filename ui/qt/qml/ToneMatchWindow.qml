// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match window (ai.tone_match_plugin, ADR-0309, docs/design/
// tone-match.md; the neural flow amends it, ai.tone_match_neural,
// docs/design/tone-match-neural.md). Three tabs: Match (the reference, the
// mode and its ceiling, the fit and its result, and the native chain search),
// Tone (the fitted model's ten controls on the Insert panel's cells) and
// Library (base models, this session's tones, presets). The window draws what
// ToneMatchController and its neural controller report; it keeps no state of
// its own beyond which tab is open. Opened from a track's insert menu; it
// never replaces the insert panel. While a search or a fit runs only Cancel
// works and the window does not close.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var tm: controller
    readonly property var nc: controller.neural
    readonly property var v: tm.view
    readonly property var en: v.enabled
    readonly property var nv: nc.view
    readonly property var nen: nv.enabled
    readonly property var dc: controller.drum
    // Kick or Snare is chosen: the drum flow's results replace the guitar's.
    readonly property bool drumMode: controller.drumMode
    // 0 Match, 1 Tone, 2 Library.
    property int tab: 0
    readonly property bool busy: en.stop || nen.stop
    signal insertPanelRequested(int track, int slot)
    objectName: "toneMatchWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show(track) {
        tm.open(track)
        tab = 0
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (busy) return
        visible = false
    }
    function openTab(index) {
        tab = index
        if (index === 2) nc.refreshLibrary()
    }

    Connections {
        target: win.tm
        function onInsertPanelRequested(track, slot) { win.insertPanelRequested(track, slot) }
    }

    Keys.onEscapePressed: if (en.stop) tm.stop(); else if (nen.stop) nc.stop(); else close()
    Keys.onReturnPressed: if (drumMode) { if (en.match) tm.match() } else if (nen.match) nc.match(); else if (en.match) tm.match()

    MouseArea { anchors.fill: parent }
    DropArea {
        anchors.fill: parent
        enabled: win.tab === 0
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
                    available: !win.busy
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

        Row {  // the tabs
            id: tabBar
            x: Theme.space3
            y: header.height + Theme.space1
            spacing: Theme.space2
            Repeater {
                model: ["Match", "Tone", "Library"]
                SButton {
                    required property int index
                    required property string modelData
                    objectName: "toneTab_" + modelData
                    width: 88
                    height: 28
                    text: modelData
                    active: win.tab === index
                    available: !win.drumMode || index === 0
                    tip: available ? "" : "The Tone and Library tabs belong to the guitar's model fit."
                    onClicked: if (available) win.openTab(index)
                }
            }
        }

        Column {  // a refusal the operator must see: held, not the 2.5 s status line
            id: notices
            x: Theme.space3
            y: tabBar.y + tabBar.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            Text {
                objectName: "toneNotice"
                width: parent.width
                visible: text.length > 0
                height: visible ? implicitHeight : 0
                wrapMode: Text.Wrap
                text: win.tm.notice
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                MouseArea { anchors.fill: parent; onClicked: win.tm.dismissNotice() }
            }
            Text {
                objectName: "toneNeuralNotice"
                width: parent.width
                visible: text.length > 0
                height: visible ? implicitHeight : 0
                wrapMode: Text.Wrap
                text: win.nc.notice
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                MouseArea { anchors.fill: parent; onClicked: win.nc.dismissNotice() }
            }
        }

        Flickable {
            id: results
            objectName: "toneResults"
            x: Theme.space3
            y: notices.y + notices.height + Theme.space2
            width: parent.width - 2 * Theme.space3
            height: footer.y - y - Theme.space2
            contentWidth: width
            contentHeight: win.tab === 0 ? matchTab.implicitHeight
                         : win.tab === 1 ? toneTab.implicitHeight : libTab.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Column {  // Match
                id: matchTab
                objectName: "toneMatchTab"
                visible: win.tab === 0
                width: results.width
                spacing: Theme.space2
                ToneMatchReference { width: parent.width; tm: win.tm }
                ToneMatchModeBlock { width: parent.width; nc: win.nc; visible: !win.drumMode }
                Text {
                    objectName: "toneStatus"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: win.tm.statusLine
                    color: win.tm.statusHeld ? Theme.caution : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                ToneMatchFitProgress { width: parent.width; nc: win.nc; visible: !win.drumMode && win.nv.showProgress }
                ToneMatchTierResult { width: parent.width; nc: win.nc; visible: !win.drumMode && nv.showResult }
                ToneMatchChainResults { width: parent.width; tm: win.tm; popupParent: sheet; visible: !win.drumMode }
                ToneMatchDrumBlock { width: parent.width; dc: win.dc; popupParent: sheet; visible: win.drumMode }
            }
            ToneMatchToneTab {
                id: toneTab
                visible: win.tab === 1
                width: results.width
                nc: win.nc
                popupParent: sheet
            }
            ToneMatchLibraryTab {
                id: libTab
                visible: win.tab === 2
                width: results.width
                nc: win.nc
            }
        }

        Item {  // footer
            id: footer
            x: Theme.space3
            y: parent.height - height - Theme.space2
            width: parent.width - 2 * Theme.space3
            height: 40

            Item {  // Match tab: the native chain's A/B and Apply, as in the base spec
                anchors.fill: parent
                visible: win.tab === 0
                Row {
                    id: abRow
                    anchors.verticalCenter: parent.verticalCenter
                    visible: win.v.cards.length > 0
                    SButton {
                        objectName: "toneAbReference"
                        width: 96; height: 28
                        // Drawn only when the chain can be rendered for listening (en.ab).
                        visible: win.en.ab
                        text: "Reference"
                        active: !win.v.abMine
                        available: win.en.ab
                        tip: win.v.abNote
                        onClicked: if (available) win.tm.setAbMine(false)
                    }
                    SButton {
                        objectName: "toneAbMine"
                        width: 96; height: 28
                        // Drawn only when the chain can be rendered for listening (en.ab).
                        visible: win.en.ab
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
                        available: !win.busy && (win.en.cancel || win.en.close)
                        onClicked: if (available) win.close()
                    }
                    SButton {
                        objectName: "toneApply"
                        height: 32; width: 104
                        visible: !win.en.close
                        primary: true
                        text: "Apply"
                        active: win.en.apply
                        available: win.en.apply
                        onClicked: if (available) win.tm.apply()
                    }
                }
            }

            Item {  // Tone tab: save, the native chain instead, Cancel and Apply
                anchors.fill: parent
                visible: win.tab === 1
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.space2
                    SButton {
                        objectName: "toneSavePreset"
                        width: 120; height: 28
                        text: "Save as preset"
                        available: win.nen.savePreset
                        onClicked: if (available) win.nc.saveAsPreset()
                    }
                    SButton {
                        objectName: "toneNativeInstead"
                        width: 160; height: 32
                        text: "Native chain instead"
                        available: win.nen.nativeInstead
                        onClicked: if (available) { win.tab = 0; win.tm.match() }
                    }
                }
                Row {
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: Theme.space2
                    SButton {
                        objectName: "toneNeuralOpenInserts"
                        visible: win.nv.state === "applied"
                        height: 32
                        text: "Open insert panel"
                        onClicked: {
                            win.insertPanelRequested(win.tm.track, win.nc.appliedSlot)
                            win.close()
                        }
                    }
                    SButton {
                        objectName: "toneNeuralCancel"
                        height: 32; width: 88
                        text: win.nv.state === "applied" ? "Close" : "Cancel"
                        available: !win.busy
                        onClicked: if (available) win.close()
                    }
                    SButton {
                        objectName: "toneNeuralApply"
                        height: 32; width: 104
                        visible: win.nv.state !== "applied"
                        primary: true
                        text: "Apply"
                        active: win.nen.apply
                        available: win.nen.apply
                        onClicked: if (available) win.nc.apply()
                    }
                }
            }

            Item {  // Library tab
                anchors.fill: parent
                visible: win.tab === 2
                SButton {
                    objectName: "toneLibraryClose"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    height: 32; width: 88
                    text: "Close"
                    available: !win.busy
                    onClicked: if (available) win.close()
                }
            }
        }
    }
}
