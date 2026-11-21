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
            available: !owner.eachOn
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
                text: owner.targetLufs + " LUFS"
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
    }
    Text {
        objectName: "bounceNormaliseHint"
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.eachOn
              ? "Does not apply to one file each: stems are never normalised."
              : "Normalise applies one gain to reach the target and never raises peaks past -1 dBFS: a mix without a limiter may end below -12 LUFS."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
