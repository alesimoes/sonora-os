// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one place Sonora Loudness names the models' properties (ADR-0354). Every
// view below takes plain values; a renamed model property is fixed here and
// nowhere else.
//
//   loudness  LoudnessModel: the readings (they follow the monitored source)
//   monitor   the monitor source model (ui/qt/src/loudness/): the source list,
//             the scope, the correlation, histogram, dynamics and alarms
//
// A model that is missing, or a value it does not have, reads as "no
// reading": the views draw a dash, never a zero that looks like silence.
import QtQuick
import Sonora

QtObject {
    id: bind
    property QtObject loudness: null
    property QtObject monitor: null

    // --- is there anything to show ---------------------------------------------
    readonly property bool wired: monitor !== null
    readonly property bool alive: loudness !== null && loudness.alive === true
        && (monitor === null || monitor.live !== false)
    // The monitored source's name, "Off" included.
    readonly property string sourceLabel: monitor !== null && monitor.sourceLabel ? monitor.sourceLabel : "Off"
    readonly property bool sourceOff: monitor !== null && monitor.sourceKind === "off"

    // --- the source selector ---------------------------------------------------
    // [{ kind: "off"|"master"|"bus"|"track", id: int, label: string }, ...]
    readonly property var sources: monitor !== null && monitor.sources ? monitor.sources : []
    readonly property string sourceKind: monitor !== null && monitor.sourceKind ? monitor.sourceKind : "off"
    readonly property int sourceId: monitor !== null && monitor.sourceId !== undefined ? monitor.sourceId : -1
    function select(kind, id) { if (monitor !== null) monitor.selectSource(kind, id) }

    // --- the figures (LoudnessModel) -------------------------------------------
    readonly property string integratedText: loudness !== null ? loudness.integratedText : "--"
    readonly property string momentaryText: loudness !== null ? loudness.momentaryText : "--"
    readonly property string shortTermText: loudness !== null ? loudness.shortTermText : "--"
    readonly property string rangeText: loudness !== null ? loudness.rangeText : "--"
    readonly property string truePeakText: loudness !== null ? loudness.truePeakText : "--"
    readonly property double momentary: loudness !== null ? loudness.momentary : -200
    readonly property double shortTerm: loudness !== null ? loudness.shortTerm : -200
    readonly property bool truePeakOver: loudness !== null && loudness.truePeakOver
    readonly property double target: loudness !== null ? loudness.targetLufs : -23
    readonly property double tolerance: loudness !== null ? loudness.toleranceLu : 1
    readonly property string targetText: loudness !== null ? loudness.targetText : ""
    readonly property string deltaText: loudness !== null ? loudness.deltaText : ""
    readonly property int verdict: loudness !== null ? loudness.verdict : 0
    readonly property double balanceLr: loudness !== null ? loudness.balanceLr : 0
    readonly property double balanceMs: loudness !== null ? loudness.balanceMs : -200
    readonly property bool canReset: monitor !== null ? monitor.canReset !== false : (loudness !== null && loudness.canReset)
    // A held refusal (an engine without the tap, a reset refused): kept on the
    // window until the model clears it, never a status-line flash.
    readonly property string refusal: monitor !== null && monitor.refusal ? monitor.refusal
                                      : loudness !== null && loudness.refusal ? loudness.refusal : ""
    function reset() {
        if (monitor !== null) monitor.reset()
        else if (loudness !== null) loudness.reset()
    }

    // --- the stereo image ------------------------------------------------------
    // Frames that carry the scope: the goniometer item polls copyPoints().
    readonly property QtObject scope: monitor !== null && monitor.scope ? monitor.scope : null
    // Phase correlation after the 300 ms integration, -1..+1; above 1 = none yet.
    readonly property double correlation: monitor !== null && monitor.correlation !== undefined ? monitor.correlation
                                          : loudness !== null ? loudness.correlation : 2
    // The last 60 s, oldest first, one value per correlationStepSec.
    readonly property var correlationHistory: monitor !== null && monitor.correlationHistory ? monitor.correlationHistory : []
    readonly property double correlationStepSec: monitor !== null && monitor.correlationStepSec ? monitor.correlationStepSec : 0.1
    readonly property double correlationSpanSec: monitor !== null && monitor.correlationSpanSec ? monitor.correlationSpanSec : 60

    // --- histogram and dynamics ------------------------------------------------
    // Counts per bin; bin i covers histogramFirst + i * histogramStep .. LUFS.
    readonly property var histogramBins: monitor !== null && monitor.histogramBins ? monitor.histogramBins : []
    readonly property double histogramFirst: monitor !== null && monitor.histogramFirst !== undefined ? monitor.histogramFirst : -70
    readonly property double histogramStep: monitor !== null && monitor.histogramStep ? monitor.histogramStep : 0.5
    // Short-term LUFS and the running LRA in LU, oldest first, one per dynamicsStepSec.
    readonly property var dynamicsShortTerm: monitor !== null && monitor.dynamicsShortTerm ? monitor.dynamicsShortTerm : []
    readonly property var dynamicsRange: monitor !== null && monitor.dynamicsRange ? monitor.dynamicsRange : []
    readonly property double dynamicsStepSec: monitor !== null && monitor.dynamicsStepSec ? monitor.dynamicsStepSec : 1

    // --- the alarms (visual only) ----------------------------------------------
    readonly property bool alarmOverTarget: monitor !== null && monitor.alarmOverTarget === true
    readonly property bool alarmTruePeak: monitor !== null && monitor.alarmTruePeak === true
    readonly property bool alarmPhase: monitor !== null && monitor.alarmCorrelation === true
    readonly property double ceilingDb: monitor !== null && monitor.alarmCeilingDb !== undefined ? monitor.alarmCeilingDb : -1
    readonly property double phaseBelow: monitor !== null && monitor.alarmCorrelationBelow !== undefined ? monitor.alarmCorrelationBelow : 0
    readonly property double phaseHoldSec: monitor !== null && monitor.alarmCorrelationHoldSec !== undefined ? monitor.alarmCorrelationHoldSec : 3

    // Bumped by the model each time its views have something new to draw.
    readonly property int tick: monitor !== null && monitor.tick !== undefined ? monitor.tick : 0
}
