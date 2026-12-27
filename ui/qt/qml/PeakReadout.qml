// SPDX-License-Identifier: GPL-3.0-or-later
//
// The highest level a strip has reached, in dBFS, under its meter
// (strip_peaks.h). It holds until cleared: a click clears this strip's, an
// Alt-click every strip's. Red once the strip has reached full scale.
import QtQuick
import Sonora

Rectangle {
    id: peak
    required property ShellModel shell
    // StripPeaks::Kind: 0 a track, 1 an aux return, 2 the Master.
    required property int kind
    required property int index
    readonly property var peaks: shell.stripPeaks
    readonly property bool over: { peaks.revision; return peaks.over(kind, index) }

    width: 30
    height: 13
    radius: Theme.radiusSmall
    color: over ? Theme.record : Theme.sunken
    border.color: Theme.borderSubtle
    Text {
        objectName: peak.objectName.length > 0 ? peak.objectName + "Text" : ""
        anchors.centerIn: parent
        text: { peak.peaks.revision; return peak.peaks.text(peak.kind, peak.index) }
        color: peak.over ? Theme.textOnAccent : Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 } }
    }
    MouseArea {
        anchors.fill: parent
        onClicked: (m) => {
            if (m.modifiers & Qt.AltModifier) peak.peaks.clearAll()
            else peak.peaks.clear(peak.kind, peak.index)
        }
    }
}
