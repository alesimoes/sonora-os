// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a dynamic EQ band is doing (ADR-0396 section 7), in two bars on the
// band's own controls: LEVEL, the sound its threshold is compared with, with
// the threshold marked on it and what passes the mark in red; and MOVES, how
// far the gain has gone of the range it may go. The level is there before the
// band has a range, so the threshold can be set by eye, and a range of 0 says
// in words that the band does nothing: attack and threshold turned with no
// range is a band that looks broken.
import QtQuick
import Sonora

Item {
    id: view
    property var band: null          // one of InsertModel::panelNodes
    property var values: ({})        // InsertModel::panelMeterValues
    property color ink: Theme.text
    property color tint: Theme.input
    property int px: 10

    readonly property bool shown: band !== null && band.levelMeter !== undefined && band.levelMeter !== ""
                                  && band.hasThreshold === true
    readonly property var level: shown ? values[band.levelMeter] : undefined
    // Far below the scale is a band nobody listens to, or silence.
    readonly property bool heard: level !== undefined && level.valid === true && level.value > -100
    readonly property real over: heard ? level.value - band.threshold : 0
    readonly property bool passing: heard && over > 0
    readonly property var moved: shown && band.dynMeter !== "" ? values[band.dynMeter] : undefined
    readonly property bool acting: moved !== undefined && moved.valid === true
    readonly property bool still: shown && band.range === 0
    readonly property real markAt: shown ? scaled(band.threshold) : 0
    function scaled(db) {
        return Math.max(0, Math.min(1, (db - band.thresholdMin) / Math.max(1, band.thresholdMax - band.thresholdMin)))
    }

    readonly property real labelW: 5 * px
    readonly property real textW: 14 * px
    readonly property real wellW: Math.max(20, width - labelW - textW - 8)

    implicitHeight: 36
    Accessible.role: Accessible.ProgressBar
    Accessible.name: shown ? band.name + " level against its threshold" : ""
    Accessible.description: levelText.text + ", " + movedText.text

    component Words: Text {
        color: view.ink
        font { family: Theme.fontFamily; pixelSize: view.px; weight: Font.DemiBold; features: { "tnum": 1 } }
    }

    Words { y: 1; text: "LEVEL" }
    Rectangle {
        x: view.labelW; y: 1
        width: view.wellW; height: 12; radius: 2
        color: "#14181c"; border.color: "#050507"
        Rectangle {
            objectName: "bandLevelUnder"
            x: 1; y: 2; height: 8
            width: view.heard ? (parent.width - 2) * Math.min(view.markAt, view.scaled(view.level.value)) : 0
            color: "#7f93a6"
        }
        Rectangle {
            objectName: "bandLevelOver"
            x: 1 + (parent.width - 2) * view.markAt; y: 2; height: 8
            width: view.passing ? (parent.width - 2) * (view.scaled(view.level.value) - view.markAt) : 0
            color: Theme.alarm
        }
        // The threshold: it moves with its knob.
        Rectangle {
            objectName: "bandThresholdMark"
            x: Math.max(0, Math.min(parent.width - width, 1 + (parent.width - 2) * view.markAt - 1))
            y: -2; width: 2; height: 16
            color: "#ffffff"
        }
    }
    Words {
        id: levelText
        objectName: "bandLevelText"
        x: view.labelW + view.wellW + 8; y: 1
        text: !view.heard ? "--" : view.level.text + (view.passing ? "  +" + view.over.toFixed(1) + " over" : "")
        color: view.passing ? Theme.alarm : view.ink
    }

    Words { y: 21; text: "MOVES" }
    Rectangle {
        x: view.labelW; y: 21
        width: view.wellW; height: 12; radius: 2
        color: "#14181c"; border.color: "#050507"
        Rectangle {
            objectName: "bandMovedBar"
            x: 1; y: 2; height: 8
            width: view.acting && !view.still
                   ? (parent.width - 2) * Math.min(1, Math.abs(view.moved.value / view.band.range)) : 0
            color: view.tint
        }
    }
    Words {
        id: movedText
        objectName: "bandMovedText"
        x: view.labelW + view.wellW + 8; y: 21
        text: view.still ? "Range 0: does nothing"
              : !view.acting ? "--"
              : view.moved.value.toFixed(1) + " of " + (view.shown ? view.band.range.toFixed(1) : "") + " dB"
    }
}
