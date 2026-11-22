// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > About Sonora (ADR-0343): this interface's version and the
// engine's, side by side, because they are separate processes (ADR-0007)
// and an update half done leaves them apart; then the build, the channel,
// the licence with its text, and the credits. An engine that cannot say
// reads "unknown". Nothing here touches the network.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property var about
    // The update check's model (ADR-0344); null where there is none.
    property var updates: null
    property Item mover: win
    // What the lower pane shows: the credits or the licence text.
    property bool showLicense: false

    width: 480
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: about.open
    onVisibleChanged: if (visible) showLicense = false

    MouseArea { anchors.fill: parent }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    component Fact: Row {
        id: fact
        property string label
        property string value
        spacing: Theme.space2
        width: parent.width
        Text {
            width: 130
            text: fact.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        TextEdit {
            width: fact.width - 130 - Theme.space2
            text: fact.value
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.Wrap
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
    }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        spacing: Theme.space2

        Item {
            width: parent.width
            height: 22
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
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                text: "About " + win.about.productName
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "aboutClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.about.open = false
            }
        }

        Fact { objectName: "aboutUiVersion"; label: "Interface version"; value: win.about.uiVersion }
        Fact { objectName: "aboutEngineVersion"; label: "Engine version"; value: win.about.engineVersion }
        Fact { label: "Build"; value: win.about.uiBuildId + (win.about.engineBuildId !== win.about.uiBuildId ? "  (engine: " + win.about.engineBuildId + ")" : "") }
        Fact { label: "Date"; value: win.about.uiCommitDate }
        Fact { label: "Installed as"; value: win.about.uiChannel }
        Fact { label: "Engine protocol"; value: win.about.engineProtocol }
        Fact { visible: win.about.imageBuildId !== ""; label: "System image"; value: win.about.imageBuildId }
        Fact { label: "Licence"; value: win.about.license }
        Loader {
            objectName: "aboutUpdates"
            width: parent.width
            active: win.updates !== null
            sourceComponent: UpdateStatusRow { updates: win.updates }
        }

        Rectangle {
            objectName: "aboutRestartNotice"
            visible: win.about.versionsDiffer
            width: parent.width
            height: notice.implicitHeight + 2 * Theme.space2
            radius: Theme.radius
            color: Theme.raised
            border.color: Theme.caution
            Text {
                id: notice
                anchors { fill: parent; margins: Theme.space2 }
                text: "The interface and the engine are different builds. Restart Sonora to finish the update."
                wrapMode: Text.WordWrap
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }

        Row {
            spacing: Theme.space1
            SButton {
                objectName: "aboutCredits"
                text: "Credits"; implicitWidth: 110; implicitHeight: 26
                active: !win.showLicense
                onClicked: win.showLicense = false
            }
            SButton {
                objectName: "aboutLicenseText"
                text: "Licence text"; implicitWidth: 110; implicitHeight: 26
                active: win.showLicense
                onClicked: win.showLicense = true
            }
            SButton {
                objectName: "aboutCopy"
                text: "Copy information"; implicitWidth: 140; implicitHeight: 26
                onClicked: win.about.copyToClipboard()
            }
        }

        Rectangle {
            width: parent.width
            height: 200
            color: Theme.sunken
            border.color: Theme.borderSubtle
            clip: true
            Flickable {
                id: pane
                anchors { fill: parent; margins: Theme.space2 }
                contentHeight: paneText.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                TextEdit {
                    id: paneText
                    objectName: "aboutPaneText"
                    width: pane.width
                    text: win.showLicense ? win.about.licenseText : win.about.credits
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
        }
    }
}
