// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Library tab (docs/design/tone-match-neural.md 5): the base models of our
// library (read-only here; a damaged one stays listed and is never used), the
// tones saved in this session (they travel with it), and the user's presets.
// Each section folds as the Insert panel's sections do. Empty states say what
// to do next.
import QtQuick
import Sonora

Column {
    id: lib
    required property var nc
    readonly property var libData: nc.library
    objectName: "toneLibraryTab"
    spacing: Theme.space2

    // A section heading that folds its body.
    component Heading: Item {
        id: h
        property string title
        property bool open: true
        signal toggled()
        width: parent ? parent.width : 736
        height: 24
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: h.title.toUpperCase()
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: h.open ? "-" : "+"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
        }
        MouseArea { anchors.fill: parent; onClicked: { h.open = !h.open; h.toggled() } }
    }

    // --- base models: read-only ---
    Heading { id: baseHead; objectName: "toneLibraryBaseHeading"; title: "Base models" }
    Text {
        objectName: "toneLibraryBaseEmpty"
        visible: baseHead.open && lib.libData.baseModels.length === 0
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: lib.libData.baseEmpty
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Column {
        width: parent.width
        spacing: Theme.space2
        visible: baseHead.open
        Repeater {
            model: lib.libData.baseModels
            Rectangle {
                id: base
                required property var modelData
                objectName: "toneBaseRow_" + modelData.name
                width: lib.width
                height: 40
                radius: Theme.radius
                color: Theme.raised
                border.color: Theme.borderSubtle
                Row {
                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    spacing: Theme.space2
                    Text {
                        width: 176
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        text: base.modelData.name
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    Text {
                        width: 88
                        anchors.verticalCenter: parent.verticalCenter
                        text: base.modelData.architecture
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Text {
                        width: 200
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        text: base.modelData.damaged ? "Damaged - not used" : base.modelData.trainedOn
                        color: base.modelData.damaged ? Theme.caution : Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Rectangle {
                        visible: base.modelData.nc
                        width: 56
                        height: 16
                        anchors.verticalCenter: parent.verticalCenter
                        radius: 3
                        color: "transparent"
                        border.color: Theme.caution
                        Text {
                            anchors.centerIn: parent
                            text: "NC model"
                            color: Theme.caution
                            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
                        }
                    }
                }
            }
        }
    }

    // --- tones in this session ---
    Heading { id: tonesHead; objectName: "toneLibraryTonesHeading"; title: "Tones in this session" }
    Text {
        objectName: "toneLibraryTonesEmpty"
        visible: tonesHead.open && lib.libData.tones.length === 0
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: lib.libData.tonesEmpty
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Column {
        width: parent.width
        spacing: Theme.space2
        visible: tonesHead.open
        Repeater {
            model: lib.libData.tones
            ToneMatchLibraryRow {
                required property var modelData
                width: lib.width
                tone: modelData
                nc: lib.nc
                kind: "session"
            }
        }
    }

    // --- presets: the user library, outside any session ---
    Heading { id: presetsHead; objectName: "toneLibraryPresetsHeading"; title: "Presets" }
    Text {
        objectName: "toneLibraryPresetsEmpty"
        visible: presetsHead.open && lib.libData.presets.length === 0
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: lib.libData.presetsEmpty
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Column {
        width: parent.width
        spacing: Theme.space2
        visible: presetsHead.open
        Repeater {
            model: lib.libData.presets
            ToneMatchLibraryRow {
                required property var modelData
                width: lib.width
                tone: modelData
                nc: lib.nc
                kind: "preset"
            }
        }
    }

    // --- what the operator imported: captures and responses, outside any session ---
    ToneMatchShelf { width: lib.width; ctl: lib.nc.shelf }
}
