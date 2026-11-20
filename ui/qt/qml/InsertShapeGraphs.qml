// SPDX-License-Identifier: GPL-3.0-or-later
//
// The insert panel's slice D graphs (ADR-0272): the harmonics of a saturating
// plugin beside its transfer curve, the LFO of a modulation plugin with its
// live phase, a delay's echoes. One of them shows at a time, by the graph kind
// the panel got from the plugin's curve units; the others take no room.
import QtQuick
import Sonora

Item {
    id: graphs
    property string kind: "none"
    property var curve: []
    property string auxId: ""
    property var auxCurve: []
    property var graph: ({})
    property string tstate: "none"
    readonly property string empty: tstate === "stopped" ? "the plugin stopped publishing" : "waiting for the plugin"
    readonly property bool harmonics: kind === "transfer" && auxId !== ""
    height: harmonicsFrame.height + shapeFrame.height + decayFrame.height
    readonly property bool hasCurve: curve !== undefined && curve.length > 1
    readonly property bool hasHarmonics: harmonics && auxCurve !== undefined && auxCurve.length >= 7

    Column {
        width: parent.width
        spacing: Theme.space2
        GraphFrame {
            id: harmonicsFrame
            objectName: "harmonicsFrame"
            visible: graphs.harmonics && hasData
            hasData: graphs.hasHarmonics
            width: parent.width
            title: "ADDED HARMONICS (OF A -12 DBFS SINE)"
            xAxis: "harmonic number (2 to 8)"
            yAxis: "level below the fundamental (dB)"
            HarmonicsView {
                id: harmonicsView
                objectName: "harmonicsView"
                visible: graphs.harmonics
                width: visible ? 212 : 0
                height: visible ? 120 : 0
                levels: graphs.auxCurve
                emptyText: graphs.empty
            }
        }
        GraphFrame {
            id: shapeFrame
            objectName: "shapeFrame"
            visible: graphs.kind === "shape" && hasData
            hasData: graphs.hasCurve
            width: parent.width
            title: "LFO SHAPE"
            xAxis: "time (one cycle)"
            yAxis: "modulation (-1 to +1, times depth)"
            note: "dot: live phase"
            ShapeView {
                id: shapeView
                objectName: "shapeView"
                visible: graphs.kind === "shape"
                width: parent.width
                height: visible ? 160 : 0
                curve: graphs.curve
                curveRight: graphs.auxCurve
                live: graphs.graph.live === true
                hasPhase: graphs.graph.other !== undefined && graphs.graph.other.phase !== undefined
                phase: hasPhase ? graphs.graph.other.phase : 0
                emptyText: graphs.empty
            }
        }
        GraphFrame {
            id: decayFrame
            objectName: "decayFrame"
            visible: graphs.kind === "decay" && hasData
            hasData: graphs.hasCurve
            width: parent.width
            title: "ECHOES"
            xAxis: "time (s, 0 to 4)"
            yAxis: "level (dB)"
            DecayView {
                id: decayView
                objectName: "decayView"
                visible: graphs.kind === "decay"
                width: parent.width
                height: visible ? 160 : 0
                curve: graphs.curve
                curveRight: graphs.auxCurve
                emptyText: graphs.empty
            }
        }
    }
}
