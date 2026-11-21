// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one level meter of the app (ui.meter_notation, ADR-0298): one or two
// bars on the dBFS scale of meter_model.h, a tick column whose numbers come
// from MeterScale, and a label under each bar ("M" for one, "L" "R" for
// two). Track, bus, aux and master strips, the edit header and the plug-in
// panel all draw their level through this item; nothing else instantiates
// Meter, so the scale, the zones and the notation cannot drift apart.
//
// Where the level comes from: a shell source (channel / bus / aux, as the
// strips read the engine's peaks) or, for a plug-in, `levels` in dB.
import QtQuick
import Sonora

Item {
    id: lm
    property int channels: 1                 // 1 or 2 bars
    property bool showTicks: false
    property bool showLabels: true
    property var source: null
    property int channel: -1                 // a track
    property bool bus: false                 // the monitor bus: bar 0 left, bar 1 right
    property int auxBus: -1                  // an aux return
    property real barWidth: 8
    property real monoWidth: barWidth
    property string leftName: ""             // objectNames of the bars
    property string rightName: ""
    // Plug-in mode: dB per bar and whether the plug-in published them.
    property var levels: []
    property bool levelsValid: false

    readonly property var labels: channels >= 2 ? ["L", "R"] : ["M"]
    readonly property var tickLabels: MeterScale.marks.map(db => MeterScale.markText(db))
    readonly property bool levelMode: levels.length > 0
    readonly property real labelH: showLabels ? 10 : 0
    readonly property real tickW: showTicks ? 17 : 0
    readonly property real barsH: Math.max(0, height - labelH)
    readonly property real bar0W: channels >= 2 ? barWidth : monoWidth
    readonly property real barsW: channels >= 2 ? 2 * barWidth + 2 : monoWidth
    readonly property real barsX: width - barsW
    implicitWidth: tickW + barsW
    implicitHeight: 120

    Repeater {
        model: lm.showTicks ? MeterScale.marks : []
        Text {
            required property real modelData
            objectName: "levelTick"
            x: lm.barsX - lm.tickW
            width: lm.tickW - 2
            horizontalAlignment: Text.AlignRight
            y: MeterScale.yOf(modelData, lm.barsH) - height / 2
            text: MeterScale.markText(modelData)
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 } }
        }
    }
    Meter {
        objectName: lm.leftName
        x: lm.barsX
        width: lm.bar0W
        height: lm.barsH
        source: lm.source
        channel: lm.channel
        busSide: lm.bus ? 0 : -1
        auxBus: lm.auxBus
        side: lm.auxBus >= 0 || lm.channels >= 2 ? 0 : -1
        levelValid: lm.levelMode && lm.levelsValid
        levelDb: lm.levelMode ? lm.levels[0] : -200
    }
    Loader {
        active: lm.channels >= 2
        x: lm.barsX + lm.barWidth + 2
        width: lm.barWidth
        height: lm.barsH
        sourceComponent: Meter {
            objectName: lm.rightName
            source: lm.source
            channel: lm.channel
            busSide: lm.bus ? 1 : -1
            auxBus: lm.auxBus
            side: lm.bus ? -1 : 1
            levelValid: lm.levelMode && lm.levelsValid && lm.levels.length > 1
            levelDb: lm.levelMode && lm.levels.length > 1 ? lm.levels[1] : -200
        }
    }
    Repeater {
        model: lm.showLabels ? lm.labels : []
        Text {
            required property string modelData
            required property int index
            objectName: "levelLabel"
            x: lm.barsX + index * (lm.barWidth + 2)
            width: index === 0 ? lm.bar0W : lm.barWidth
            y: lm.barsH
            horizontalAlignment: Text.AlignHCenter
            text: modelData
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold }
        }
    }
}
