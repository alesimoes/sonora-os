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
    height: harmonicsView.height + shapeView.height + decayView.height

    Column {
        width: parent.width
        HarmonicsView {
            id: harmonicsView
            objectName: "harmonicsView"
            visible: graphs.harmonics
            width: visible ? 212 : 0
            height: visible ? 120 : 0
            levels: graphs.auxCurve
            emptyText: graphs.empty
        }
        ShapeView {
            id: shapeView
            objectName: "shapeView"
            visible: graphs.kind === "shape"
            width: graphs.width
            height: visible ? 160 : 0
            curve: graphs.curve
            curveRight: graphs.auxCurve
            live: graphs.graph.live === true
            hasPhase: graphs.graph.other !== undefined && graphs.graph.other.phase !== undefined
            phase: hasPhase ? graphs.graph.other.phase : 0
            emptyText: graphs.empty
        }
        DecayView {
            id: decayView
            objectName: "decayView"
            visible: graphs.kind === "decay"
            width: graphs.width
            height: visible ? 160 : 0
            curve: graphs.curve
            curveRight: graphs.auxCurve
            emptyText: graphs.empty
        }
    }
}
