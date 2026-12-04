// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness alarm lamps (ADR-0354): integrated loudness over the target
// plus its tolerance, true peak over the ceiling (held until Reset), and the
// phase correlation under its threshold for the hold time. Visual only: no
// sound. Each lamp prints the rule it follows under it, so a lit lamp says
// what it caught. With no reading every lamp is dark and says "no reading";
// a dark lamp must never mean "not looking".
import QtQuick
import Sonora

Item {
    id: row
    property bool valid: false
    property bool overTarget: false
    property bool truePeak: false
    property bool phase: false
    property string targetRule: ""
    property string peakRule: ""
    property string phaseRule: ""
    property color ink: "#aeb5ae"
    implicitHeight: 58

    component Lamp: Item {
        id: lamp
        property bool lit: false
        property string legend
        property string rule
        width: row.width / 3
        height: row.height
        Rectangle {
            id: bulb
            x: Theme.space2; y: Theme.space1
            width: 16; height: 16; radius: 8
            color: lamp.lit ? Theme.alarm : "#2a1514"
            border.color: lamp.lit ? "#ffb4a8" : "#000000"
            // The glow of a lit lamp.
            Rectangle {
                anchors.centerIn: parent
                width: 30; height: 30; radius: 15
                visible: lamp.lit
                color: Qt.rgba(Theme.alarm.r, Theme.alarm.g, Theme.alarm.b, 0.28)
                z: -1
            }
        }
        PlateLabel {
            anchors { left: bulb.right; leftMargin: Theme.space2; verticalCenter: bulb.verticalCenter }
            text: lamp.legend
            ink: lamp.lit ? "#ffd9d2" : row.ink
        }
        Text {
            anchors { left: parent.left; right: parent.right; top: bulb.bottom
                      leftMargin: Theme.space2; rightMargin: Theme.space2; topMargin: Theme.space1 + 2 }
            elide: Text.ElideRight
            text: row.valid ? lamp.rule : "no reading"
            color: "#7d847d"
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }

    Row {
        anchors.fill: parent
        Lamp {
            objectName: "loudnessAlarmTarget"
            lit: row.valid && row.overTarget
            legend: "Over target"
            rule: row.targetRule
        }
        Lamp {
            objectName: "loudnessAlarmTruePeak"
            lit: row.valid && row.truePeak
            legend: "True peak"
            rule: row.peakRule
        }
        Lamp {
            objectName: "loudnessAlarmPhase"
            lit: row.valid && row.phase
            legend: "Phase"
            rule: row.phaseRule
        }
    }
}
