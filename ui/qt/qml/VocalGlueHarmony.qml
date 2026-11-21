// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Harmony tab of the Vocal Glue window (docs/design/vocal-glue-window.md
// 1.2): the key with its confidence, the voices in scale degrees, low cut and
// formant offset, Render, Preview and Add as tracks. It draws
// VocalGlueController.harmony and sends its gestures back; what is enabled,
// and every sentence, is decided by HarmonyModel. The vibrato slider is shown
// disabled: its value is stored and reported, never applied.
import QtQuick
import Sonora

Column {
    id: tab
    required property var vg
    readonly property var v: vg.harmony
    readonly property var en: v.enabled
    signal askPath(string kind)
    spacing: Theme.space2
    objectName: "vocalGlueHarmony"

    readonly property var presetNames: ["Third above + sixth below", "Third above", "Thirds above and below",
                                        "Octave down and fifth", "Unison double"]

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    component Small: Text {
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }

    Item {
        width: parent.width
        height: 28
        Overline { id: keyLab; text: "KEY"; width: 60; anchors.verticalCenter: parent.verticalCenter }
        Text {
            id: keyText
            objectName: "vgKeyText"
            anchors { left: keyLab.right; verticalCenter: parent.verticalCenter }
            width: 144
            text: tab.v.keyText
            color: tab.v.uncertain ? Theme.caution : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Rectangle {
            id: confBar
            visible: tab.v.keyKnown
            anchors { left: keyText.right; verticalCenter: parent.verticalCenter }
            width: 96
            height: 6
            radius: 3
            color: Theme.sunken
            Rectangle { width: parent.width * tab.v.confidence; height: parent.height; radius: 3; color: Theme.textSecondary }
            Rectangle { x: parent.width / 2; width: 1; height: parent.height; color: tab.v.uncertain ? Theme.caution : Theme.text }
        }
        Small {
            objectName: "vgConfidence"
            anchors { left: confBar.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: tab.v.confidenceText + (tab.v.keyLabel.length > 0 ? "  " + tab.v.keyLabel : "")
        }
    }
    Row {
        spacing: Theme.space2
        Overline { text: "KEY"; width: 60; anchors.verticalCenter: parent.verticalCenter; opacity: 0 }
        VocalGlueStepper {
            objectName: "vgTonic"
            choices: tab.v.keyNames
            index: tab.v.tonic
            enabledStepper: tab.en.keyControls
            onChosen: (i) => tab.vg.setKey(i, tab.v.minor)
        }
        VocalGlueStepper {
            objectName: "vgMode"
            choices: ["major", "minor"]
            index: tab.v.minor ? 1 : 0
            labelWidth: 64
            enabledStepper: tab.en.keyControls
            onChosen: (i) => tab.vg.setKey(tab.v.tonic, i === 1)
        }
        SButton {
            objectName: "vgDetect"
            width: 88
            text: "Detect key"
            available: tab.en.detectKey
            onClicked: if (available) tab.vg.detectKey()
        }
        SButton {
            objectName: "vgConfirm"
            width: 72
            text: "Confirm"
            active: tab.v.uncertain
            available: tab.en.confirm
            onClicked: if (available) tab.vg.confirmKey()
        }
        SButton {
            objectName: "vgUseDetected"
            width: 100
            text: "Use detected"
            available: tab.en.useDetected
            onClicked: if (available) tab.vg.useDetected()
        }
    }
    Item {
        width: parent.width
        height: 24
        Overline { id: mixLab; text: "MIX"; width: 60; anchors.verticalCenter: parent.verticalCenter }
        Text {
            objectName: "vgMixText"
            anchors { left: mixLab.right; right: chooseMix.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
            elide: Text.ElideMiddle
            text: tab.vg.mixText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            id: chooseMix
            objectName: "vgChooseMix"
            anchors.right: parent.right
            width: 112
            text: "Choose file..."
            available: tab.en.keyControls
            onClicked: if (available) tab.askPath("mix")
        }
    }

    Row {
        spacing: Theme.space2
        Overline { text: "PRESET"; width: 60; anchors.verticalCenter: parent.verticalCenter }
        VocalGlueStepper {
            objectName: "vgPreset"
            choices: tab.presetNames
            index: tab.v.preset
            labelWidth: 200
            enabledStepper: tab.en.presets
            onChosen: (i) => tab.vg.setPreset(i)
        }
    }

    Repeater {
        model: tab.v.voices
        Column {
            id: voice
            required property var modelData
            property bool expanded: false
            width: tab.width
            objectName: "vgVoice_" + modelData.index
            Item {
                width: parent.width
                height: 28
                SButton {
                    id: use
                    objectName: "vgUse_" + voice.modelData.index
                    width: 24
                    height: 24
                    anchors.verticalCenter: parent.verticalCenter
                    text: voice.modelData.use ? "x" : ""
                    active: voice.modelData.use
                    available: tab.en.voices
                    onClicked: if (available) tab.vg.setVoiceUse(voice.modelData.index, !voice.modelData.use)
                }
                Text {
                    id: num
                    anchors { left: use.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    width: 16
                    text: voice.modelData.index + 1
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                VocalGlueStepper {
                    id: interval
                    objectName: "vgInterval_" + voice.modelData.index
                    anchors { left: num.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    choices: tab.v.intervalChoices
                    index: voice.modelData.degree + 7
                    labelWidth: 104
                    enabledStepper: tab.en.voices
                    onChosen: (i) => tab.vg.setDegree(voice.modelData.index, i - 7)
                }
                VocalGlueSlider {
                    id: level
                    objectName: "vgLevel_" + voice.modelData.index
                    anchors { left: interval.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    from: -40; to: 0
                    value: voice.modelData.level
                    label: "level " + voice.modelData.levelText
                    enabledSlider: tab.en.voices
                    onMoved: (x) => tab.vg.setLevel(voice.modelData.index, Math.round(x * 2) / 2)
                }
                Small {
                    id: levelText
                    anchors { left: level.right; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    width: 56
                    text: voice.modelData.levelText
                }
                VocalGlueSlider {
                    id: pan
                    objectName: "vgPan_" + voice.modelData.index
                    anchors { left: levelText.right; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    from: -1; to: 1
                    value: voice.modelData.pan
                    label: "pan " + voice.modelData.panText
                    enabledSlider: tab.en.voices
                    onMoved: (x) => tab.vg.setPan(voice.modelData.index, Math.round(x * 20) / 20)
                }
                Small {
                    anchors { left: pan.right; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    width: 48
                    text: voice.modelData.panText
                }
                SButton {
                    objectName: "vgHumanise_" + voice.modelData.index
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: 24
                    height: 24
                    text: voice.expanded ? "v" : ">"
                    onClicked: voice.expanded = !voice.expanded
                }
            }
            Item {
                visible: voice.expanded
                width: parent.width
                height: visible ? 24 : 0
                Row {
                    spacing: Theme.space1
                    anchors.verticalCenter: parent.verticalCenter
                    x: 40
                    Small { text: "timing"; anchors.verticalCenter: parent.verticalCenter }
                    VocalGlueSlider {
                        from: 0; to: 30
                        value: voice.modelData.timing
                        label: "timing"
                        enabledSlider: tab.en.voices
                        onMoved: (x) => tab.vg.setTiming(voice.modelData.index, Math.round(x))
                    }
                    Small { text: "pitch"; anchors.verticalCenter: parent.verticalCenter }
                    VocalGlueSlider {
                        from: 0; to: 25
                        value: voice.modelData.cents
                        label: "pitch"
                        enabledSlider: tab.en.voices
                        onMoved: (x) => tab.vg.setCents(voice.modelData.index, Math.round(x))
                    }
                    Small { text: "vibrato"; anchors.verticalCenter: parent.verticalCenter; opacity: 0.6 }
                    VocalGlueSlider {
                        objectName: "vgVibrato_" + voice.modelData.index
                        from: 0; to: 1.5
                        value: voice.modelData.vibrato
                        label: "vibrato, not applied in this version"
                        enabledSlider: false
                    }
                }
            }
            Small {
                visible: voice.expanded
                width: parent.width
                height: visible ? 16 : 0
                leftPadding: 40
                text: voice.modelData.humaniseText
            }
        }
    }
    Item {
        width: parent.width
        height: 24
        SButton {
            id: add
            objectName: "vgAddVoice"
            width: 96
            text: "+ Add voice"
            available: tab.en.addVoice
            onClicked: if (available) tab.vg.addVoice()
        }
        Small { anchors { left: add.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                text: tab.v.voiceCountText }
    }

    Row {
        spacing: Theme.space2
        Small { text: "Low cut"; anchors.verticalCenter: parent.verticalCenter }
        VocalGlueSlider {
            objectName: "vgLowCut"
            from: 20; to: 1000; log: true
            value: tab.v.lowCut
            label: "low cut " + tab.v.lowCutText
            enabledSlider: tab.en.voices
            onMoved: (x) => tab.vg.setLowCut(Math.round(x))
        }
        Small { text: tab.v.lowCutText; width: 56; anchors.verticalCenter: parent.verticalCenter }
        Small { text: "Formant offset"; anchors.verticalCenter: parent.verticalCenter }
        VocalGlueSlider {
            objectName: "vgFormant"
            from: -2; to: 2
            value: tab.v.formant
            label: "formant offset " + tab.v.formantText
            enabledSlider: tab.en.voices
            onMoved: (x) => tab.vg.setFormant(Math.round(x * 10) / 10)
        }
        Small { text: tab.v.formantText; width: 48; anchors.verticalCenter: parent.verticalCenter }
        Small { text: tab.v.formantsLabel; anchors.verticalCenter: parent.verticalCenter }
    }
    Small { objectName: "vgNotes"; width: parent.width; elide: Text.ElideRight; text: tab.v.notesText }
    Repeater {
        model: tab.v.warnings
        Text {
            required property string modelData
            objectName: "vgWarning"
            width: tab.width
            wrapMode: Text.Wrap
            text: modelData
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Item {
        width: parent.width
        height: 32
        SButton {
            id: render
            objectName: "vgRender"
            width: 120
            height: 32
            text: tab.v.renderLabel
            active: tab.en.render
            available: tab.en.render
            onClicked: if (available) tab.vg.render()
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            SButton {
                objectName: "vgPreview"
                width: 96
                height: 32
                text: "Preview"
                available: tab.en.preview
                tip: tab.en.preview ? "" : tab.v.previewNote
                onClicked: if (available) tab.vg.preview()
            }
            SButton {
                objectName: "vgAddTracks"
                width: 128
                height: 32
                text: "Add as tracks"
                active: tab.en.addTracks
                available: tab.en.addTracks
                onClicked: if (available) tab.vg.addAsTracks()
            }
        }
    }
    Item {
        visible: tab.v.showProgress
        width: parent.width
        height: visible ? 24 : 0
        Small { id: progressText; objectName: "vgProgressText"; anchors.verticalCenter: parent.verticalCenter; text: tab.v.progressText }
        Rectangle {
            anchors { left: progressText.right; right: stop.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            height: 8
            radius: 4
            color: Theme.sunken
            Rectangle { width: parent.width * tab.v.progress; height: parent.height; radius: 4; color: Theme.accent }
        }
        SButton {
            id: stop
            objectName: "vgStop"
            anchors.right: parent.right
            width: 72
            text: "Cancel"
            onClicked: tab.vg.cancel()
        }
    }
    Text {
        objectName: "vgHarmonyStatus"
        width: parent.width
        height: 16
        text: tab.v.status
        elide: Text.ElideRight
        color: tab.v.alarm ? Theme.alarm : (tab.v.caution || tab.v.held ? Theme.caution : Theme.textSecondary)
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
