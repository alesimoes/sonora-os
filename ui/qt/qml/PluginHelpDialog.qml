// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "?" of the insert panel: the help of the plug-in on it, as a modal over
// the whole window. Overview, how to use it, every control, the technical
// details and the circuit drawing, from the JSON that also builds the site
// (PluginHelpModel, docs/plugins). Esc, the Close button or a click outside
// closes it. While it is open the shell's key profile stands aside, as for
// every panel that takes keys, so a letter typed here is never a command.
import QtQuick
import Sonora

Item {
    id: dlg
    // PluginHelpModel of the panel's plug-in; the shell, to step the key profile aside.
    property var help: null
    property var shell: null
    property bool open: false
    readonly property var page: help !== null && help.available ? help.content : ({})

    objectName: "pluginHelpDialog"
    visible: open
    focus: open
    z: 10000

    function show() {
        if (help === null || !help.available) return
        open = true
        if (shell !== null) shell.setTextEntry(true)
        scroll.contentY = 0
        card.forceActiveFocus()
    }
    function close() {
        if (!open) return
        open = false
        if (shell !== null) shell.setTextEntry(false)
    }
    Keys.onEscapePressed: (e) => { dlg.close(); e.accepted = true }

    // Everything under it is out of reach: a click outside the card closes, it never falls through.
    Rectangle {
        anchors.fill: parent
        color: Theme.shadow
        opacity: 0.6
        MouseArea { anchors.fill: parent; onClicked: dlg.close() }
    }

    component Heading: Text {
        property string section
        objectName: "pluginHelpSection_" + section
        width: parent.width
        topPadding: Theme.space3
        color: Theme.accent
        font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
    }
    component Body: Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }

    Rectangle {
        id: card
        width: Math.min(820, dlg.width - 2 * Theme.space4)
        height: Math.min(dlg.height - 2 * Theme.space4, 780)
        anchors.centerIn: parent
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        focus: dlg.open
        Keys.onEscapePressed: (e) => { dlg.close(); e.accepted = true }
        MouseArea { anchors.fill: parent }

        Item {
            id: bar
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            height: titleColumn.implicitHeight
            Column {
                id: titleColumn
                anchors { left: parent.left; right: closeButton.left; rightMargin: Theme.space2 }
                spacing: 2
                Text {
                    objectName: "pluginHelpTitle"
                    width: parent.width
                    elide: Text.ElideRight
                    text: dlg.page.title !== undefined ? dlg.page.title : ""
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle + 4; weight: Font.DemiBold }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: dlg.page.tagline !== undefined ? dlg.page.tagline : ""
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
            }
            SButton {
                id: closeButton
                objectName: "pluginHelpClose"
                anchors { right: parent.right; top: parent.top }
                text: "Close"
                tip: "Close the help (Esc)"
                implicitHeight: 22
                onClicked: dlg.close()
            }
        }
        Rectangle {
            id: rule
            anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: Theme.space3 }
            height: 1
            color: Theme.borderSubtle
        }

        Flickable {
            id: scroll
            objectName: "pluginHelpScroll"
            anchors { left: parent.left; right: parent.right; top: rule.bottom; bottom: parent.bottom
                      leftMargin: Theme.space4; rightMargin: Theme.space4; bottomMargin: Theme.space3 }
            clip: true
            contentWidth: width
            contentHeight: sections.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: sections
                width: scroll.width - Theme.space3
                spacing: Theme.space2

                Heading { section: "overview"; text: "Overview" }
                Body { objectName: "pluginHelpWhat"; text: dlg.page.what !== undefined ? dlg.page.what : "" }
                Body { text: "When to use it"; font.weight: Font.DemiBold }
                Repeater {
                    model: dlg.page.when !== undefined ? dlg.page.when : []
                    delegate: Body { required property string modelData; text: "•  " + modelData }
                }

                Heading { section: "how"; text: "How to use it" }
                Repeater {
                    model: dlg.page.how_to !== undefined ? dlg.page.how_to : []
                    delegate: Body {
                        required property string modelData
                        required property int index
                        text: (index + 1) + ".  " + modelData
                    }
                }

                Heading { section: "controls"; text: "Controls" }
                PluginHelpControls {
                    width: parent.width
                    controls: dlg.page.controls !== undefined ? dlg.page.controls : []
                }

                Heading { section: "technical"; text: "Technical details" }
                Repeater {
                    model: dlg.page.technical !== undefined ? dlg.page.technical : []
                    delegate: Body {
                        required property var modelData
                        textFormat: Text.StyledText
                        text: "<b>" + modelData.topic + ".</b> " + modelData.text.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                    }
                }

                Heading { section: "circuit"; text: "Circuit" }
                Image {
                    id: circuit
                    objectName: "pluginHelpCircuit"
                    source: dlg.open && dlg.help !== null ? dlg.help.circuitUrl : ""
                    width: Math.min(parent.width, 780)
                    height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0
                    sourceSize.width: 1560
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    asynchronous: false
                }
                Body {
                    text: dlg.page.circuit_caption !== undefined ? dlg.page.circuit_caption : ""
                    color: Theme.textSecondary
                    font.pixelSize: Theme.textSmall
                }
                Item { width: 1; height: Theme.space2 }
            }
        }
    }
}
