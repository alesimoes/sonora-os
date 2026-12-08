// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's LOUDNESS block: Normalise, its target and the hint under
// them. Moved out of BounceWindow.qml unchanged (the file was at its 500-line
// guideline), the way BounceRangeBlock and BounceStemsBlock were.
import QtQuick
import Sonora

Column {
    id: block
    required property var owner
    width: parent.width
    spacing: Theme.space2

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    Overline { text: "LOUDNESS" }
    Row {
        spacing: Theme.space2
        SButton {
            objectName: "bounceNormalise"
            text: "Normalise"; implicitWidth: 96
            available: !owner.eachOn && !owner.loudOwned
            active: owner.normalise && !owner.eachOn
            onClicked: owner.normalise = !owner.normalise
        }
        SButton {
            objectName: "bounceTargetDown"
            text: "−"; implicitWidth: 24; implicitHeight: 24
            available: owner.normalise && !owner.eachOn && owner.targetLufs > -30
            onClicked: if (owner.targetLufs > -30) owner.targetLufs -= 1
        }
        Rectangle {
            width: 80; height: 24
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.borderSubtle
            opacity: owner.normalise && !owner.eachOn ? 1.0 : 0.45
            Text {
                objectName: "bounceTargetValue"
                anchors.centerIn: parent
                text: (owner.loudOwned ? Math.round(owner.loud.chainTarget) : owner.targetLufs) + " LUFS"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
        }
        SButton {
            objectName: "bounceTargetUp"
            text: "+"; implicitWidth: 24; implicitHeight: 24
            available: owner.normalise && !owner.eachOn && owner.targetLufs < -6
            onClicked: if (owner.targetLufs < -6) owner.targetLufs += 1
        }
        SButton {
            objectName: "bounceOverride"
            visible: owner.loudOwned && !owner.eachOn
            text: "Override..."; implicitWidth: 104; implicitHeight: 24
            onClicked: owner.setOverride(true)
        }
    }
    Text {
        objectName: "bounceLoudnessOwned"
        visible: owner.loudOwned && !owner.eachOn
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.loud.line || ""
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    Text {
        objectName: "bounceLoudnessSum"
        visible: owner.loud.owned === true && owner.loudOverride && !owner.eachOn
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.loud.sumLine || ""
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }
    Text {
        objectName: "bounceLoudnessPeak"
        visible: owner.loud.owned === true && owner.loudOverride && owner.loud.warn === true && !owner.eachOn
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.loud.warnLine || ""
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    SButton {
        objectName: "bounceRemoveOverride"
        visible: owner.loud.owned === true && owner.loudOverride && !owner.eachOn
        text: "Remove override"; implicitWidth: 120; implicitHeight: 24
        onClicked: owner.setOverride(false)
    }
    Text {
        objectName: "bounceLoudnessNotice"
        visible: owner.loudNotice.length > 0 && !owner.eachOn
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.loudNotice
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        MouseArea { anchors.fill: parent; onClicked: owner.loudNotice = "" }
    }
    Text {
        objectName: "bounceNormaliseHint"
        visible: !owner.loudOwned
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.eachOn
              ? "Does not apply to one file each: stems are never normalised."
              : "Normalise applies one gain to reach the target and never raises peaks past -1 dBFS: a mix without a limiter may end below " + owner.targetLufs + " LUFS."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
