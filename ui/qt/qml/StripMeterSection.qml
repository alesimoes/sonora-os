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

    Row {
        id: meters
        anchors { right: parent.right; rightMargin: Theme.space1 + 1 }
        y: section.metersTop
        height: section.travel + 8
        spacing: 2
        Meter {
            objectName: strip.isBus ? "busMeterL" : "mixMeter" + strip.track
            source: strip.shell
            channel: strip.isBus ? -1 : strip.track
            busSide: strip.isBus ? 0 : -1
            side: strip.stereoMeter ? 0 : -1
            width: strip.isBus || strip.stereoMeter ? 8 : 10
            height: parent.height
        }
        Loader {
            active: strip.isBus || strip.stereoMeter
            width: 8
            height: parent.height
            sourceComponent: Meter {
                objectName: strip.isBus ? "busMeterR" : "mixMeterR" + strip.track
                channel: strip.isBus ? -1 : strip.track
                busSide: strip.isBus ? 1 : -1
                side: strip.isBus ? -1 : 1
                source: strip.shell
            }
        }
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
