// SPDX-License-Identifier: GPL-3.0-or-later
//
// How far a dynamic band stands from its set gain now, on
// FrequencyResponseView: a stem from the node to where the gain is, a cap
// there and the number beside it. The view places it and shows it only for a
// band with a reading; 0.0 dB means dynamic and not moving. The number is red
// while the band's level is past its threshold.
import QtQuick
import Sonora

Item {
    id: moved
    property var reading               // one of InsertModel::panelMeterValues
    property color tint: Theme.graphBand0
    property real nodeX: 0
    property real setY: 0              // the band's node
    property real nowY: 0              // where its gain stands now
    property bool over: false          // its level is past its threshold
    property real rightEdge: 0         // the number flips left of the node at it

    Rectangle {
        objectName: "graphDynStem"
        x: moved.nodeX - 1.5
        y: Math.min(moved.setY, moved.nowY)
        width: 3
        height: Math.abs(moved.nowY - moved.setY)
        color: moved.tint
    }
    Rectangle {
        x: moved.nodeX - 6
        y: moved.nowY - 1
        width: 12
        height: 2
        color: moved.tint
    }
    Text {
        objectName: "graphDynText"
        x: moved.nodeX + 12 + width > moved.rightEdge ? moved.nodeX - 12 - width : moved.nodeX + 12
        y: moved.nowY - height / 2
        text: moved.reading !== undefined && moved.reading.valid === true ? moved.reading.text : ""
        color: moved.over ? Theme.alarm : Theme.graphText
        style: Text.Outline
        styleColor: Theme.graphWell
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.DemiBold; features: { "tnum": 1 } }
    }
}
