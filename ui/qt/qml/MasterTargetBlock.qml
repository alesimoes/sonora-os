// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's CURVE, BASS, TARGET and SCOPE rows and its actions
// (docs/design/master-assistant-window.md 2.2, 3.1). Presets hold exactly
// their row; Custom steps the figures inside -30..-6 LUFS and -3..-0.1 dBTP.
// The appliance has no file manager, so a file is a typed path or a drop.
import QtQuick
import Sonora

Column {
    id: block
    required property var ma
    readonly property var v: ma.view
    readonly property var en: v.enabled
    property string asking: ""
    spacing: Theme.space1

    component Overline: Text {
        width: 56
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }

    Row {  // the mix to analyse
        spacing: Theme.space2
        Overline { text: "MIX"; anchors.verticalCenter: parent.verticalCenter }
        Text {
            objectName: "masterSourceName"
            width: 360
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.sourceName.length > 0 ? block.v.sourceName : "no file chosen"
            elide: Text.ElideMiddle
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        SButton {
            objectName: "masterChooseSource"
            text: "Choose file..."
            available: block.en.chooseSource
            onClicked: if (available) block.asking = "source"
        }
    }
    Rectangle {  // the path field
        visible: block.asking.length > 0
        width: parent.width
        height: visible ? 28 : 0
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.accent
        TextInput {
            id: pathField
            objectName: "masterPathField"
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            clip: true
            selectByMouse: true
            focus: block.asking.length > 0
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            Keys.onEscapePressed: { block.asking = ""; text = "" }
            Keys.onReturnPressed: {
                if (text.length === 0) return
                if (block.asking === "source") block.ma.chooseSource(text)
                else block.ma.chooseReference(text)
                block.asking = ""
                text = ""
            }
        }
    }

    Row {
        spacing: Theme.space1
        Overline { text: "CURVE"; anchors.verticalCenter: parent.verticalCenter }
        SButton { objectName: "masterCurveSonora"; width: 96; height: 28; text: "Sonora curve"
                  active: !block.v.curveReference; available: block.en.curve
                  onClicked: if (available) block.ma.useSonoraCurve() }
        SButton { objectName: "masterCurveReference"; width: 120; height: 28; text: "Reference file..."
                  active: block.v.curveReference; available: block.en.curve
                  onClicked: if (available) block.asking = "reference" }
        Text {
            objectName: "masterCurveText"
            anchors.verticalCenter: parent.verticalCenter
            width: 260
            leftPadding: Theme.space2
            text: block.v.curveText
            elide: Text.ElideMiddle
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Row {  // the bass: kept, lifted, or brought to the curve
        spacing: Theme.space1
        Overline { text: "BASS"; anchors.verticalCenter: parent.verticalCenter }
        Repeater {
            model: [["keep", "Keep mine"], ["more", "More weight"], ["curve", "Follow curve"]]
            SButton {
                required property var modelData
                objectName: "masterLowEnd_" + modelData[0]
                width: 104; height: 28
                text: modelData[1]
                active: block.v.lowEnd === modelData[0]
                available: block.en.curve
                onClicked: if (available) block.ma.setLowEnd(modelData[0])
            }
        }
    }

    Row {
        spacing: Theme.space1
        Overline { text: "TARGET"; anchors.verticalCenter: parent.verticalCenter }
        Repeater {
            model: [["sonora", "Sonora -12"], ["streaming", "Streaming -14"], ["album", "Album -16"],
                    ["broadcast", "Broadcast -23"], ["custom", "Custom"]]
            SButton {
                required property var modelData
                objectName: "masterDest_" + modelData[0]
                width: 96; height: 28
                text: modelData[1]
                active: block.v.destination === modelData[0]
                available: block.en.target
                onClicked: if (available) block.ma.setDestination(modelData[0])
            }
        }
    }
    Row {
        spacing: Theme.space2
        Item { width: 56; height: 16 }
        Text {
            objectName: "masterTargetText"
            text: block.v.targetText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
    }
    Row {  // Custom: stepped inside the bounds
        visible: block.v.destination === "custom"
        spacing: Theme.space1
        Item { width: 56; height: 24 }
        SButton { objectName: "masterLufsDown"; text: "-"; width: 24; height: 24; available: block.en.target
                  onClicked: block.ma.setCustom(block.v.lufs - 0.5, block.v.ceiling) }
        Text { width: 80; height: 24; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
               text: block.v.lufs.toFixed(1) + " LUFS"; color: Theme.text
               font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } } }
        SButton { objectName: "masterLufsUp"; text: "+"; width: 24; height: 24; available: block.en.target
                  onClicked: block.ma.setCustom(block.v.lufs + 0.5, block.v.ceiling) }
        Item { width: Theme.space3; height: 24 }
        SButton { objectName: "masterCeilingDown"; text: "-"; width: 24; height: 24; available: block.en.target
                  onClicked: block.ma.setCustom(block.v.lufs, block.v.ceiling - 0.1) }
        Text { width: 80; height: 24; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
               text: block.v.ceiling.toFixed(1) + " dBTP"; color: Theme.text
               font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } } }
        SButton { objectName: "masterCeilingUp"; text: "+"; width: 24; height: 24; available: block.en.target
                  onClicked: block.ma.setCustom(block.v.lufs, block.v.ceiling + 0.1) }
    }

    Row {
        spacing: Theme.space1
        Overline { text: "SCOPE"; anchors.verticalCenter: parent.verticalCenter }
        SButton { objectName: "masterScopeWhole"; width: 96; height: 28; text: "Whole song"
                  active: !block.v.scopeRegion; available: block.en.scope
                  onClicked: if (available) block.ma.setScopeRegion(false) }
        SButton { objectName: "masterScopeRegion"; width: 96; height: 28; text: "Marked region"
                  active: block.v.scopeRegion; available: block.en.scope
                  onClicked: if (available) block.ma.setScopeRegion(true) }
        Rectangle {
            visible: block.v.scopeRegion
            width: 64; height: 24; radius: Theme.radiusSmall; color: Theme.sunken; border.color: Theme.borderSubtle
            TextInput { id: fromField; objectName: "masterRegionFrom"; anchors { fill: parent; margins: 4 }
                        color: Theme.text; clip: true; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        Keys.onReturnPressed: block.ma.setRegion(parseFloat(fromField.text), parseFloat(toField.text)) }
        }
        Rectangle {
            visible: block.v.scopeRegion
            width: 64; height: 24; radius: Theme.radiusSmall; color: Theme.sunken; border.color: Theme.borderSubtle
            TextInput { id: toField; objectName: "masterRegionTo"; anchors { fill: parent; margins: 4 }
                        color: Theme.text; clip: true; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        Keys.onReturnPressed: block.ma.setRegion(parseFloat(fromField.text), parseFloat(toField.text)) }
        }
        Text {
            visible: block.v.scopeRegion
            anchors.verticalCenter: parent.verticalCenter
            objectName: "masterRegionText"
            text: block.v.regionText + "  (seconds in the file, Return to set)"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Row {
        spacing: Theme.space2
        height: 32
        SButton {
            objectName: "masterAnalyse"
            width: 104; height: 32
            primary: true
            text: "Analyse"
            active: block.en.analyse
            available: block.en.analyse
            onClicked: if (available) block.ma.analyse()
        }
        SButton {
            objectName: "masterStop"
            width: 88; height: 32
            visible: block.en.stop
            text: "Stop"
            onClicked: block.ma.stop()
        }
        Text {
            objectName: "masterStatus"
            anchors.verticalCenter: parent.verticalCenter
            width: block.width - 104 - Theme.space2 * 2 - (block.en.stop ? 88 : 0)
            wrapMode: Text.Wrap
            text: block.v.status
            color: block.v.held ? Theme.caution : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Item {  // progress: three phases, each with its own count; no clock, no ETA
        visible: block.v.showProgress
        width: parent.width
        height: visible ? 16 : 0
        Text {
            id: progressText
            objectName: "masterProgressText"
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.progressText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {
            anchors { left: progressText.right; right: parent.right; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2 }
            height: 8; radius: 4; color: Theme.sunken
            Rectangle { width: parent.width * block.v.progressFraction; height: parent.height; radius: 4
                        color: Theme.accent }
        }
    }
}
