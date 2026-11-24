// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plug-in manager, opened from the plugin chooser's "Manage" button:
// the whole catalog, the ones that cannot be used included, and why.
// "Blocked" is the operator's own choice (Unblock undoes it); "Refused" is
// the scan's verdict, shown with its words and nothing to press. Block,
// Unblock and Rescan are engine commands: a row changes when the engine's
// next catalog says it did, never before. The star is this interface's
// favourite, which the chooser can filter by.
//
// Up and Down move the highlighted row; Return blocks it, or unblocks it when
// it is blocked (the line under the search says which); Ctrl+D stars it.
import QtQuick
import Sonora

Item {
    id: manager
    required property ShellModel shell
    property PluginManagerModel plugins: null

    onVisibleChanged: {
        if (visible) {
            search.text = plugins !== null ? plugins.search : ""
            search.forceActiveFocus()
        } else {
            search.focus = false
            shell.setTextEntry(false)
        }
    }

    readonly property var rows: plugins !== null ? plugins.rows : []
    readonly property var current: list.currentIndex >= 0 && list.currentIndex < rows.length
                                   ? rows[list.currentIndex] : null
    onRowsChanged: list.currentIndex = rows.length > 0 ? Math.min(Math.max(list.currentIndex, 0), rows.length - 1) : -1

    function move(step) {
        if (rows.length === 0) return
        list.currentIndex = Math.max(0, Math.min(rows.length - 1, list.currentIndex + step))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
    }
    // Block or Unblock the highlighted row; a refused one has nothing to do.
    function toggleBlock() {
        const r = current
        if (r === null || plugins === null) return
        if (r.blocked) plugins.unblock(r.key)
        else if (r.usable) plugins.block(r.key)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.shadow
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: manager.plugins.closeManager()
        }
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space6, 820)
        height: Math.min(parent.height - 2 * Theme.space4, 560)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Text {
            id: title
            anchors { left: parent.left; top: parent.top; margins: Theme.space4 }
            text: "Plug-in manager"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
        }
        Text {
            objectName: "managerSummary"
            anchors { left: title.right; leftMargin: Theme.space3; baseline: title.baseline
                      right: rescanButton.left; rightMargin: Theme.space3 }
            elide: Text.ElideRight
            text: manager.plugins !== null ? manager.plugins.summary : ""
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            id: rescanButton
            objectName: "managerRescan"
            anchors { right: closeButton.left; top: parent.top; margins: Theme.space3 }
            text: "Rescan"
            tip: "Look again for plug-ins in the plug-in folders"
            implicitHeight: 24
            available: manager.plugins !== null && manager.plugins.canRescan
            onClicked: manager.plugins.rescan()
        }
        SButton {
            id: closeButton
            anchors { right: parent.right; top: parent.top; margins: Theme.space3 }
            text: "Close"
            implicitHeight: 24
            onClicked: manager.plugins.closeManager()
        }

        Rectangle {
            id: searchBox
            anchors { left: side.right; right: parent.right; top: title.bottom
                      leftMargin: Theme.space3; rightMargin: Theme.space4; topMargin: Theme.space3 }
            height: 28
            radius: Theme.radius
            color: Theme.sunken
            border.color: search.activeFocus ? Theme.accent : Theme.borderSubtle
            TextInput {
                id: search
                objectName: "managerSearch"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                color: Theme.text
                selectionColor: Theme.selectionFill
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                onActiveFocusChanged: manager.shell.setTextEntry(activeFocus)
                onTextChanged: if (manager.plugins !== null) manager.plugins.search = text
                Keys.onEscapePressed: manager.plugins.closeManager()
                Keys.onUpPressed: manager.move(-1)
                Keys.onDownPressed: manager.move(1)
                Keys.onReturnPressed: manager.toggleBlock()
                Keys.onEnterPressed: manager.toggleBlock()
                Keys.onPressed: (event) => {
                    if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_D
                            && manager.current !== null) {
                        manager.plugins.toggleFavourite(manager.current.key)
                        event.accepted = true
                    }
                }
            }
            Text {
                anchors { fill: parent; leftMargin: Theme.space2 }
                verticalAlignment: Text.AlignVCenter
                visible: search.text.length === 0
                text: "Search by name, vendor or group"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }

        Column {
            id: side
            anchors { left: parent.left; top: searchBox.top; leftMargin: Theme.space4 }
            width: 156
            spacing: 2
            Text {
                text: "SHOW"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
            }
            Repeater {
                model: [["all", "All plug-ins"], ["favourites", "Favourites"], ["unusable", "Blocked or refused"]]
                SButton {
                    required property var modelData
                    width: side.width
                    implicitHeight: 24
                    bold: false
                    fontPx: Theme.textSmall
                    alignLeft: true
                    tip: text
                    text: modelData[1]
                    active: manager.plugins !== null && manager.plugins.show === modelData[0]
                    onClicked: manager.plugins.show = modelData[0]
                }
            }
            Item { width: 1; height: Theme.space3 }
            Text {
                text: "GROUP"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
            }
            Repeater {
                model: manager.plugins !== null ? [""].concat(manager.plugins.categories) : []
                SButton {
                    required property string modelData
                    width: side.width
                    implicitHeight: 24
                    bold: false
                    fontPx: Theme.textSmall
                    alignLeft: true
                    tip: text
                    text: modelData.length === 0 ? "Any group" : modelData
                    active: manager.plugins !== null && manager.plugins.category === modelData
                    onClicked: manager.plugins.category = modelData
                }
            }
        }

        // Why Block, Unblock and Rescan are drawn unavailable, when they are.
        Text {
            objectName: "managerReadOnly"
            anchors { left: side.left; right: side.right; bottom: parent.bottom; bottomMargin: Theme.space4 }
            visible: manager.plugins !== null && (!manager.plugins.canBlock || !manager.plugins.canRescan)
            wrapMode: Text.Wrap
            text: manager.plugins !== null && !manager.plugins.canBlock && !manager.plugins.canRescan
                  ? "This engine is older than this interface: blocking, unblocking and rescanning plug-ins are not available. Update the engine."
                  : manager.plugins !== null && !manager.plugins.canBlock
                    ? "This engine cannot block or unblock plug-ins (it is older than this interface). Update the engine."
                    : "This engine cannot rescan plug-ins (it is older than this interface). Update the engine."
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }

        // One line on what the buttons do.
        Text {
            id: help
            objectName: "managerHelp"
            anchors { left: searchBox.left; right: searchBox.right; top: searchBox.bottom; topMargin: Theme.space2 }
            wrapMode: Text.Wrap
            text: "Block keeps a plug-in out of the chooser until you Unblock it; Rescan looks for new or changed plug-ins."
                  + (manager.current === null ? ""
                     : manager.current.blocked ? "  Enter unblocks: " + manager.current.name
                     : manager.current.usable ? "  Enter blocks: " + manager.current.name : "")
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        ListView {
            id: list
            objectName: "managerList"
            highlightMoveDuration: 0
            highlight: Rectangle {
                z: 2
                radius: Theme.radius
                color: "transparent"
                border.color: Theme.accent
                border.width: 2
            }
            anchors { left: searchBox.left; right: searchBox.right; top: help.bottom
                      bottom: noticeBar.visible ? noticeBar.top : parent.bottom
                      topMargin: Theme.space2; bottomMargin: Theme.space3 }
            clip: true
            spacing: 2
            model: manager.rows
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool usable: modelData.usable
                width: list.width
                height: usable ? 40 : 58
                radius: Theme.radius
                color: Theme.raised
                border.color: modelData.blocked ? Theme.caution : Theme.borderSubtle

                Text {
                    id: star
                    anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: rowName.verticalCenter }
                    width: 24
                    horizontalAlignment: Text.AlignHCenter
                    text: row.modelData.favourite ? "★" : "☆"
                    color: row.modelData.favourite ? Theme.accent : Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    MouseArea {
                        anchors { fill: parent; topMargin: -8; bottomMargin: -8 }
                        onClicked: {
                            manager.plugins.toggleFavourite(row.modelData.key)
                            search.forceActiveFocus()
                        }
                    }
                }
                Text {
                    id: rowName
                    anchors { left: star.right; top: parent.top; leftMargin: Theme.space1; topMargin: Theme.space1 }
                    text: row.modelData.name
                    color: row.usable ? Theme.text : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                }
                Text {
                    id: rowFormat
                    anchors { left: rowName.right; leftMargin: Theme.space2; baseline: rowName.baseline }
                    text: row.modelData.format + (row.modelData.version.length > 0 ? " " + row.modelData.version : "")
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
                // ADR-0017 Y2: a Windows build through the bridge says so.
                Rectangle {
                    visible: row.modelData.bridge.length > 0
                    anchors { left: rowFormat.right; leftMargin: Theme.space2; verticalCenter: rowFormat.verticalCenter }
                    width: bridgeText.implicitWidth + 2 * Theme.space1
                    height: bridgeText.implicitHeight + 2
                    radius: Theme.radiusSmall
                    color: Theme.sunken
                    border.color: Theme.borderStrong
                    Text {
                        id: bridgeText
                        anchors.centerIn: parent
                        text: row.modelData.bridge
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
                    }
                }
                Text {
                    anchors { left: rowName.left; right: action.left; top: rowName.bottom; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: row.modelData.vendor + (row.modelData.category.length > 0 ? "  ·  " + row.modelData.category : "")
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    visible: !row.usable
                    anchors { left: rowName.left; right: action.left; bottom: parent.bottom
                              rightMargin: Theme.space2; bottomMargin: Theme.space1 }
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    // A block's words start "blocked by you" (ADR-0065), said as they are.
                    text: row.modelData.blocked
                          ? row.modelData.refusal.charAt(0).toUpperCase() + row.modelData.refusal.slice(1)
                          : "Refused by its scan: " + row.modelData.refusal
                    color: Theme.caution
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    id: stateBadge
                    visible: !row.usable
                    anchors { right: action.left; rightMargin: Theme.space2; verticalCenter: rowName.verticalCenter }
                    text: row.modelData.blocked ? "BLOCKED" : "REFUSED"
                    color: row.modelData.blocked ? Theme.caution : Theme.alarm
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold; letterSpacing: 0.6 }
                }
                SButton {
                    id: action
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    width: 84
                    implicitHeight: 24
                    visible: row.usable || row.modelData.blocked
                    text: row.modelData.blocked ? "Unblock" : "Block"
                    available: manager.plugins !== null && manager.plugins.canBlock
                    tip: available ? "" : "This engine cannot block plug-ins; update it"
                    onClicked: row.modelData.blocked ? manager.plugins.unblock(row.modelData.key)
                                                     : manager.plugins.block(row.modelData.key)
                }
            }
        }
        Text {
            anchors.centerIn: list
            visible: list.count === 0
            width: list.width - 2 * Theme.space4
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: manager.plugins === null || !manager.plugins.hasCatalog
                  ? "The engine has not sent its plug-in catalog."
                  : manager.plugins.catalogSize === 0
                    ? "The engine found no plug-ins. Install LV2 or VST3 plug-ins, then press Rescan."
                  : "No plug-in matches these filters."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }

        // A refusal held until dismissed, never the status line's 2.5 s.
        Rectangle {
            id: noticeBar
            objectName: "managerNotice"
            visible: manager.plugins !== null && manager.plugins.notice.length > 0
            anchors { left: searchBox.left; right: searchBox.right; bottom: parent.bottom; bottomMargin: Theme.space4 }
            height: 32
            radius: Theme.radius
            color: Theme.alarmSurface
            border.color: Theme.alarm
            Text {
                anchors { left: parent.left; right: dismiss.left; verticalCenter: parent.verticalCenter
                          leftMargin: Theme.space2; rightMargin: Theme.space2 }
                elide: Text.ElideRight
                text: manager.plugins !== null ? manager.plugins.notice : ""
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            SButton {
                id: dismiss
                anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                text: "Dismiss"
                implicitHeight: 22
                onClicked: manager.plugins.dismissNotice()
            }
        }
    }
}
