// SPDX-License-Identifier: GPL-3.0-or-later
//
// Window > Mix Assistant (docs/design/mix-assistant-window.md, ADR-0307): what
// do you want, Suggest, the plan as diffs badged by source, Apply as one undo
// step. Native steps come from the engine and are never hidden; Claude is
// optional, and when it cannot answer a line says why. Nothing changes until
// Apply. The window shows and sends; it edits nothing itself.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property QtObject assistant
    required property ShellModel shell
    property Item mover: win
    // Where "Select" takes a report line; null in a test that has no session.
    property QtObject session: null

    width: 456
    height: Math.max(480, Math.min(640, (mover.parent ? mover.parent.height : 640) - 2 * Theme.space6))
    radius: Theme.radius
    color: Theme.window
    border.color: Theme.borderStrong
    visible: assistant.open
    onVisibleChanged: if (visible) intentInput.forceActiveFocus()

    MouseArea { anchors.fill: parent }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    function statusColour(kind) {
        return kind === "caution" ? Theme.caution : kind === "alarm" ? Theme.alarm : Theme.textSecondary
    }

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    component GroupHeading: Item {
        id: heading
        property string label
        property string trailing
        width: parent.width
        height: 16
        Overline { anchors.verticalCenter: parent.verticalCenter; text: heading.label }
        Text {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: heading.trailing
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
    }

    // --- header: the title drags the window, the cross closes it ---
    Rectangle {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 36
        radius: Theme.radius
        color: Theme.panel
        MouseArea {
            anchors.fill: parent
            property point grab
            onPressed: (m) => grab = Qt.point(m.x, m.y)
            onPositionChanged: (m) => {
                const room = win.mover.parent
                win.mover.x = Math.max(0, Math.min(room.width - win.width, win.mover.x + m.x - grab.x))
                win.mover.y = Math.max(0, Math.min(room.height - win.height, win.mover.y + m.y - grab.y))
            }
        }
        Text {
            anchors { left: parent.left; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
            text: "Mix Assistant"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
        }
        SButton {
            objectName: "assistantClose"
            anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: "×"; implicitWidth: 24; implicitHeight: 24; fontPx: Theme.textBody
            onClicked: win.assistant.open = false
        }
    }

    // --- what do you want ---
    Rectangle {
        id: intentBlock
        anchors { left: parent.left; right: parent.right; top: header.bottom }
        height: intentColumn.implicitHeight + 2 * Theme.space2
        color: Theme.panel
        Column {
            id: intentColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
            spacing: Theme.space1
            Overline { text: "WHAT DO YOU WANT?" }
            Row {
                spacing: Theme.space2
                Rectangle {
                    width: intentColumn.width - 88 - Theme.space2
                    height: 28
                    radius: Theme.radiusSmall
                    color: Theme.sunken
                    border.color: intentInput.activeFocus ? Theme.accent : Theme.borderSubtle
                    TextInput {
                        id: intentInput
                        objectName: "assistantIntent"
                        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        maximumLength: 300
                        color: Theme.text
                        selectionColor: Theme.selectionFill
                        selectedTextColor: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                        text: win.assistant.intent
                        onTextEdited: win.assistant.intent = text
                        // While it has the keyboard the profile's keys are off:
                        // typing a space must not start the transport.
                        onActiveFocusChanged: win.shell.setTextEntry(activeFocus)
                        Keys.onEscapePressed: win.assistant.cancel()
                        Keys.onReturnPressed: (e) => {
                            if (e.modifiers & Qt.ControlModifier) win.assistant.apply()
                            else win.assistant.suggest()
                        }
                        Keys.onEnterPressed: (e) => {
                            if (e.modifiers & Qt.ControlModifier) win.assistant.apply()
                            else win.assistant.suggest()
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: intentInput.text.length === 0
                            text: "e.g. vocal forward, less mud"
                            color: Theme.textTertiary
                            font: intentInput.font
                        }
                    }
                }
                SButton {
                    objectName: "assistantSuggest"
                    text: "Suggest"
                    implicitWidth: 88; implicitHeight: 28
                    visible: win.assistant.available
                    active: win.assistant.canSuggest
                    available: win.assistant.canSuggest
                    onClicked: win.assistant.suggest()
                }
            }
            // A Flow: the three choices wrap onto a second line instead of running past the window.
            Flow {
                width: parent.width
                spacing: Theme.space2
                visible: win.assistant.available
                Text {
                    height: 24
                    verticalAlignment: Text.AlignVCenter
                    text: "Scope"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                ChoiceDropDown {
                    key: "assistantScope"
                    width: 120; implicitHeight: 24; height: 24
                    labels: win.assistant.scopes
                    current: win.assistant.scope
                    popupParent: win
                    onPicked: (i) => win.assistant.scope = i
                    onReset: win.assistant.scope = 0
                }
                Text {
                    height: 24
                    verticalAlignment: Text.AlignVCenter
                    text: "Style"
                    opacity: win.assistant.styleEnabled ? 1.0 : 0.4
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                ChoiceDropDown {
                    key: "assistantStyle"
                    width: 140; implicitHeight: 24; height: 24
                    enabled: win.assistant.styleEnabled
                    opacity: enabled ? 1.0 : 0.4
                    labels: win.assistant.styles
                    current: win.assistant.style
                    popupParent: win
                    onPicked: (i) => win.assistant.style = i
                    onReset: win.assistant.style = 0
                }
                SButton {
                    objectName: "assistantFromReference"
                    text: win.assistant.referenceStyle.length > 0 ? "From reference *" : "From reference..."
                    implicitWidth: 116; implicitHeight: 24
                    visible: !!win.assistant.refx && win.assistant.styleEnabled
                    onClicked: win.assistant.refx.open = !win.assistant.refx.open
                }
            }
            Text {
                objectName: "assistantStatus"
                width: parent.width
                height: 20
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                text: win.assistant.status
                color: win.statusColour(win.assistant.statusKind)
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }

    // --- the plan ---
    // A real Flickable: wheel, drag and the bar all move it. ScrollFrame is
    // for strip sections where a drag means something else, and its bar is
    // only a picture, which left a long list cut off with no way down.
    Flickable {
        id: scroller
        objectName: "assistantScroll"
        anchors { left: parent.left; right: parent.right; rightMargin: Theme.space3
                  top: intentBlock.bottom; bottom: footer.top }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        contentWidth: width
        contentHeight: plan.height

        // What the window is for, while nothing has been suggested yet.
        Text {
            objectName: "assistantEmptyHelp"
            visible: win.assistant.available && win.assistant.totalCount === 0 && !win.assistant.busy && win.assistant.appliedLines.length === 0
            x: Theme.space4; y: Theme.space3
            width: scroller.width - 2 * Theme.space4
            wrapMode: Text.WordWrap
            lineHeight: 1.15
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            text: "Describe the mix you want (for example \"vocal forward, less mud\") and press Suggest. "
                + "The assistant measures the session and proposes changes as a list of steps: gain, buses, "
                + "parallel and space. Each step says why, and shows every value before and after.\n\n"
                + "Tick the steps you want and press Apply: they go in as one undo step. "
                + "\"From reference...\" takes the style of a track you like instead."
        }

        Column {
            id: plan
            width: scroller.width
            spacing: Theme.space2

            Loader {
                active: !!win.assistant.refx && win.assistant.refx.open && win.assistant.styleEnabled
                visible: active
                x: Theme.space2
                width: plan.width - 2 * Theme.space2
                height: active && item ? item.implicitHeight : 0
                sourceComponent: RefxPanel { refx: win.assistant.refx; shell: win.shell; width: plan.width - 2 * Theme.space2 }
            }

            // What the last Apply did, by place; stays until the next Suggest.
            Column {
                objectName: "assistantApplied"
                width: parent.width
                visible: win.assistant.appliedLines.length > 0
                GroupHeading {
                    label: "APPLIED"
                    trailing: win.assistant.appliedLines.length + (win.assistant.appliedLines.length === 1 ? " change" : " changes")
                    x: Theme.space2
                    width: parent.width - 2 * Theme.space2
                }
                Repeater {
                    model: win.assistant.appliedLines
                    Item {
                        required property var modelData
                        required property int index
                        objectName: "assistantAppliedLine_" + index
                        x: Theme.space2
                        width: plan.width - 2 * Theme.space2
                        height: Math.max(appliedText.implicitHeight, 24) + Theme.space1
                        Text {
                            id: appliedText
                            anchors { left: parent.left; right: selectButton.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: modelData.text
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                        }
                        SButton {
                            id: selectButton
                            objectName: "assistantAppliedSelect_" + index
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            visible: modelData.track >= 0 && win.session !== null
                            text: "Select"
                            implicitWidth: 56; implicitHeight: 22
                            onClicked: win.session.selectTrack(modelData.track)
                        }
                    }
                }
                SButton {
                    objectName: "assistantAppliedCopy"
                    x: Theme.space2
                    text: "Copy report"
                    implicitWidth: 104; implicitHeight: 24
                    onClicked: win.shell.copyToClipboard(win.assistant.appliedText)
                }
            }

            Column {
                width: parent.width
                visible: win.assistant.nativeSteps.length > 0 || win.assistant.nativeNote.length > 0
                GroupHeading {
                    label: "NATIVE"
                    trailing: win.assistant.nativeSteps.length + (win.assistant.nativeSteps.length === 1 ? " step" : " steps")
                    x: Theme.space2
                    width: parent.width - 2 * Theme.space2
                }
                Text {
                    objectName: "assistantNativeNote"
                    x: Theme.space2
                    width: parent.width - 2 * Theme.space2
                    visible: text.length > 0
                    wrapMode: Text.Wrap
                    text: win.assistant.nativeNote
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Repeater {
                    model: win.assistant.nativeSteps
                    AssistantStepCard {
                        required property var modelData
                        objectName: "assistantStep_" + modelData.key
                        width: plan.width
                        step: modelData
                        locked: win.assistant.listLocked
                        onToggled: (on) => win.assistant.setChecked(modelData.key, on)
                    }
                }
            }

            // Why Claude has not answered: under the native group, caution
            // coloured because native steps stay usable.
            Item {
                objectName: "assistantClaudeLineRow"
                x: Theme.space2
                width: plan.width - 2 * Theme.space2
                visible: win.assistant.claudeLine.length > 0
                height: visible ? claudeLineColumn.implicitHeight : 0
                Rectangle { width: 2; height: parent.height; color: Theme.caution }
                Column {
                    id: claudeLineColumn
                    anchors { left: parent.left; leftMargin: Theme.space2; right: parent.right }
                    Text {
                        objectName: "assistantClaudeLine"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: win.assistant.claudeLine
                        color: Theme.caution
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Text {
                        objectName: "assistantClaudeDetail"
                        width: parent.width
                        visible: text.length > 0
                        wrapMode: Text.Wrap
                        text: win.assistant.claudeDetail
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
            }

            Column {
                objectName: "assistantClaudeGroup"
                width: parent.width
                visible: win.assistant.claudeGroup
                GroupHeading {
                    label: "CLAUDE"
                    trailing: win.assistant.claudePending ? "asking..." : win.assistant.claudeSteps.length + (win.assistant.claudeSteps.length === 1 ? " step" : " steps")
                    x: Theme.space2
                    width: parent.width - 2 * Theme.space2
                }
                Row {
                    x: Theme.space2
                    height: visible ? 28 : 0
                    visible: win.assistant.claudePending
                    spacing: Theme.space2
                    Item {
                        objectName: "assistantSpinner"
                        width: 16; height: 16
                        anchors.verticalCenter: parent.verticalCenter
                        Rectangle {
                            anchors.centerIn: parent
                            width: 14; height: 14; radius: 7
                            color: "transparent"
                            border.color: Theme.borderStrong
                        }
                        Item {
                            anchors.fill: parent
                            RotationAnimator on rotation { from: 0; to: 360; duration: 1200; loops: Animation.Infinite; running: win.assistant.claudePending && win.visible }
                            Rectangle { x: 6.5; y: 0; width: 3; height: 5; radius: 1; color: Theme.accent }
                        }
                    }
                    SButton {
                        objectName: "assistantClaudeCancel"
                        text: "Cancel"
                        implicitWidth: 88; implicitHeight: 24
                        onClicked: win.assistant.cancelClaude()
                    }
                }
                Repeater {
                    model: win.assistant.claudeSteps
                    AssistantStepCard {
                        required property var modelData
                        objectName: "assistantStep_" + modelData.key
                        width: plan.width
                        step: modelData
                        locked: win.assistant.listLocked
                        onToggled: (on) => win.assistant.setChecked(modelData.key, on)
                    }
                }
            }
        }
    }

    StripScrollBar {
        flick: scroller
        vertical: true
        thumbName: "assistantScrollBar"
        z: 2
        anchors { right: parent.right; top: scroller.top; bottom: scroller.bottom }
        width: Theme.space3
    }

    // --- footer ---
    Rectangle {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 40
        radius: Theme.radius
        color: Theme.panel
        Text {
            objectName: "assistantCount"
            anchors { left: parent.left; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
            text: win.assistant.countText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Row {
            anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            SButton {
                objectName: "assistantCancel"
                text: "Cancel"
                implicitWidth: 88; implicitHeight: 28
                onClicked: win.assistant.cancel()
            }
            SButton {
                objectName: "assistantApply"
                text: win.assistant.applyLabel
                implicitWidth: 88; implicitHeight: 28
                active: win.assistant.canApply
                available: win.assistant.canApply
                onClicked: win.assistant.apply()
            }
        }
    }
}
