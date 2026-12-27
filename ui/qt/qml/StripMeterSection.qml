// SPDX-License-Identifier: GPL-3.0-or-later
//
// The meter of a channel strip and the caption over it (IN or OUT for a
// track; for the bus, that there is nothing to read). Extracted from
// ChannelStrip.qml, which keeps to the fader; it reads the strip (`strip`),
// it owns none of its state.
import QtQuick
import Sonora

Item {
    id: section
    required property Item strip
    // The fader zone's cap height and travel, which place the meter beside it.
    required property real capH
    required property real travel
    readonly property real metersTop: capH / 2 - 4

    LevelMeter {
        id: meters
        anchors { right: parent.right; rightMargin: Theme.space1 + 1 }
        y: section.metersTop
        height: section.travel + 8
        width: implicitWidth
        source: strip.shell
        channel: strip.isBus ? -1 : strip.track
        bus: strip.isBus
        channels: strip.isBus || strip.stereoMeter ? 2 : 1
        barWidth: 8
        monoWidth: 10
        showTicks: strip.width >= 90
        showLabels: strip.width >= 56
        leftName: strip.isBus ? "busMeterL" : "mixMeter" + strip.track
        rightName: strip.isBus ? "busMeterR" : "mixMeterR" + strip.track
    }
    // Under the meter, beside the fader's own foot.
    PeakReadout {
        objectName: strip.isBus ? "busPeak" : "peak" + strip.track
        anchors { right: parent.right; rightMargin: 1 }
        y: section.travel + 19
        shell: strip.shell
        kind: strip.isBus ? 2 : 0
        index: strip.isBus ? 0 : strip.track
    }
    // What the meter reads, over it: IN or OUT for a track, or for the bus,
    // that there is nothing to read.
    Text {
        objectName: strip.isBus ? "busMeterCaption" : "meterCaption" + strip.track
        visible: strip.mixer !== null
        anchors { right: meters.right; bottom: meters.top }
        text: strip.mixer === null ? "" : strip.isBus ? strip.mixer.busMeterCaption
                                                       : strip.mixer.trackMeterCaption
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold
               letterSpacing: 0.5 }
    }
}
