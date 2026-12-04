// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness faceplate (ADR-0354, docs/design/loudness-monitor.md): one
// dark brushed panel, the goniometer and the phase meter on the left, the
// figures, bars, histogram, dynamics graph and alarm lamps on the right. It
// shows what MonitorBinding gives it and holds no state of its own; every
// number carries its unit and a missing reading is a dash.
import QtQuick
import Sonora
import ".."

FacePanel {
    id: plate
    // The values, from the window's MonitorBinding.
    required property QtObject b
    readonly property real gap: Theme.space3

    // FacePanel's own lettering colour is the one the legends take here.
    ink: "#aeb5ae"
    ears: false
    finish: "brushed"
    paintTop: "#363a3d"
    paintBottom: "#27292c"
    screws: [[8, 8], [width - 8, 8], [8, height - 8], [width - 8, height - 8]]

    // --- the left column: the stereo image ----------------------------------------
    Item {
        id: imageCol
        x: plate.gap; y: plate.gap
        width: Math.round((plate.width - 3 * plate.gap) * 0.42)
        height: plate.height - 2 * plate.gap

        PlateLabel { id: stereoTitle; text: "Stereo image"; ink: plate.ink }
        GoniometerView {
            id: gonio
            objectName: "loudnessGoniometer"
            anchors { left: parent.left; right: parent.right; top: stereoTitle.bottom; bottom: balances.top
                      topMargin: 2; bottomMargin: Theme.space2 }
            source: plate.b.scope
            live: plate.b.alive && !plate.b.sourceOff
            ink: plate.ink
        }
        Column {
            id: balances
            anchors { left: parent.left; right: parent.right; bottom: needle.top; bottomMargin: Theme.space2 }
            spacing: 2
            BalanceBar {
                objectName: "loudnessBalanceLr"
                width: parent.width
                caption: "Balance L/R"
                valid: plate.b.alive && plate.b.correlation <= 1.0
                // Full travel is 12 dB, as the master's screen.
                value: Math.max(-1, Math.min(1, plate.b.balanceLr / 12))
                valueText: (plate.b.balanceLr > 0 ? "R " : plate.b.balanceLr < 0 ? "L " : "") + Math.abs(plate.b.balanceLr).toFixed(1)
                ink: plate.ink
            }
            BalanceBar {
                objectName: "loudnessBalanceMs"
                width: parent.width
                caption: "Balance M/S"
                leftText: "MID"; rightText: "SIDE"
                valid: plate.b.alive && plate.b.balanceMs > -199
                // Equal mid and side is the middle; wider than that leans to SIDE.
                value: Math.max(-1, Math.min(1, (plate.b.balanceMs + 6) / 18))
                valueText: (plate.b.balanceMs > 0 ? "+" : "") + plate.b.balanceMs.toFixed(1)
                ink: plate.ink
            }
        }
        CorrelationNeedle {
            id: needle
            objectName: "loudnessCorrelation"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            valid: plate.b.alive && !plate.b.sourceOff
            value: plate.b.correlation
            history: plate.b.correlationHistory
            spanSec: plate.b.correlationSpanSec
            stepSec: plate.b.correlationStepSec
            threshold: plate.b.phaseBelow
            tick: plate.b.tick
            ink: plate.ink
        }
    }

    // --- the right column: the loudness ---------------------------------------------
    Item {
        id: loudCol
        x: imageCol.x + imageCol.width + plate.gap; y: plate.gap
        width: plate.width - x - plate.gap
        height: plate.height - 2 * plate.gap
        readonly property real rowGap: Theme.space2
        readonly property real flexHeight: height - figures.height - bars.height - alarms.height - 4 * rowGap

        Row {
            id: figures
            width: parent.width
            height: 64
            spacing: loudCol.rowGap
            readonly property real cell: (width - 2 * spacing) / 4
            LedFigure {
                objectName: "loudnessFigureIntegrated"
                width: figures.cell * 1.6; height: figures.height
                caption: "Integrated"; unit: "LUFS"
                valid: plate.b.alive && !plate.b.sourceOff && plate.b.integratedText !== "--" && plate.b.integratedText !== "—"
                text: plate.b.integratedText
                tone: plate.b.verdict === 2 ? Theme.caution : "#ffcf6a"
                ink: plate.ink
            }
            LedFigure {
                objectName: "loudnessFigureRange"
                width: figures.cell * 1.1; height: figures.height
                caption: "Range"; unit: "LU"
                valid: plate.b.alive && !plate.b.sourceOff && plate.b.rangeText !== "--" && plate.b.rangeText !== "—"
                text: plate.b.rangeText
                ink: plate.ink
            }
            LedFigure {
                objectName: "loudnessFigureTruePeak"
                width: figures.cell * 1.3; height: figures.height
                caption: "True peak"; unit: "dBTP"
                valid: plate.b.alive && !plate.b.sourceOff && plate.b.truePeakText !== "--" && plate.b.truePeakText !== "—"
                text: plate.b.truePeakText
                tone: plate.b.truePeakOver || plate.b.alarmTruePeak ? Theme.alarm : "#ffcf6a"
                ink: plate.ink
            }
        }
        Column {
            id: bars
            anchors { left: parent.left; right: parent.right; top: figures.bottom; topMargin: loudCol.rowGap }
            height: 52
            spacing: 2
            LedBarMeter {
                objectName: "loudnessBarMomentary"
                width: parent.width
                caption: "Momentary"
                valid: plate.b.alive && !plate.b.sourceOff
                level: plate.b.momentary
                valueText: plate.b.momentaryText
                target: plate.b.target; tolerance: plate.b.tolerance
                lo: plate.b.target - 18; hi: plate.b.target + 9
                ink: plate.ink
            }
            LedBarMeter {
                objectName: "loudnessBarShortTerm"
                width: parent.width
                caption: "Short-term"
                valid: plate.b.alive && !plate.b.sourceOff
                level: plate.b.shortTerm
                valueText: plate.b.shortTermText
                target: plate.b.target; tolerance: plate.b.tolerance
                lo: plate.b.target - 18; hi: plate.b.target + 9
                ink: plate.ink
            }
        }
        LoudnessHistogramView {
            id: histogram
            objectName: "loudnessHistogram"
            anchors { left: parent.left; right: parent.right; top: bars.bottom; topMargin: loudCol.rowGap }
            height: Math.max(60, loudCol.flexHeight / 2)
            valid: plate.b.alive && !plate.b.sourceOff
            bins: plate.b.histogramBins
            first: plate.b.histogramFirst
            step: plate.b.histogramStep
            target: plate.b.target; tolerance: plate.b.tolerance
            tick: plate.b.tick
            ink: plate.ink
        }
        DynamicsGraphView {
            id: dynamics
            objectName: "loudnessDynamics"
            anchors { left: parent.left; right: parent.right; top: histogram.bottom; topMargin: loudCol.rowGap }
            height: Math.max(60, loudCol.flexHeight / 2)
            valid: plate.b.alive && !plate.b.sourceOff
            shortTerm: plate.b.dynamicsShortTerm
            range: plate.b.dynamicsRange
            stepSec: plate.b.dynamicsStepSec
            target: plate.b.target; tolerance: plate.b.tolerance
            tick: plate.b.tick
            ink: plate.ink
        }
        Item {
            id: alarms
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 58
            AlarmLedRow {
                objectName: "loudnessAlarms"
                anchors { left: parent.left; right: resetButton.left; rightMargin: Theme.space3; top: parent.top; bottom: parent.bottom }
                valid: plate.b.alive && !plate.b.sourceOff
                overTarget: plate.b.alarmOverTarget
                truePeak: plate.b.alarmTruePeak
                phase: plate.b.alarmPhase
                targetRule: plate.b.targetText.length > 0
                            ? "above " + (plate.b.target + plate.b.tolerance).toFixed(1) + " LUFS"
                            : "no target set"
                peakRule: "above " + plate.b.ceilingDb.toFixed(1) + " dBTP, held"
                phaseRule: "below " + plate.b.phaseBelow.toFixed(1) + " for " + plate.b.phaseHoldSec.toFixed(0) + " s"
                ink: plate.ink
            }
            // The reset button: restarts the integrated figure, the range, the
            // histogram and history, and releases the held true-peak lamp.
            FaceButtons {
                id: resetButton
                width: 84
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                name: "loudnessReset"
                labels: ["RESET"]
                steps: [0]
                labelsLeft: true
                ink: plate.ink
                labelPx: Theme.textSmall
                enabled: plate.b.canReset
                opacity: enabled ? 1 : 0.4
                onPicked: plate.b.reset()
            }
        }
    }
}
