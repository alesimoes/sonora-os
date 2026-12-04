// SPDX-License-Identifier: GPL-3.0-or-later
//
// The master's loudness on a screen of its own, laid out the way an engineer
// reads a loudness meter: the history as a radar (one turn is the period; the
// sweep is now, each cell's length and colour say how loud that moment was
// against the target), the big integrated figure, bars for the momentary and
// short-term levels, the range and true peak, and under them the stereo image:
// left-right balance, mid-side balance and phase correlation. Every number is
// the engine's (LoudnessModel); drawn over the Mix window, closed by its x.
import QtQuick
import Sonora

Rectangle {
    id: screen
    required property LoudnessModel loudness
    property int periodSec: 180
    // "Sonora Loudness...": the full monitor window (ADR-0354), on the master.
    signal monitorRequested()
    readonly property bool live: loudness.alive
    readonly property double target: loudness.targetLufs
    readonly property double tol: loudness.toleranceLu
    // The scale the radar and the bars share: from 18 LU under the target to 9 over.
    readonly property double lo: target - 18
    readonly property double hi: target + 9

    function fraction(level) { return Math.max(0, Math.min(1, (level - lo) / (hi - lo))) }
    function toneOf(level) {
        const d = level - target
        return d > 3 ? Theme.alarm : d > tol ? Theme.caution : d < -tol ? Theme.accent : Theme.toneWithin
    }

    radius: Theme.radius
    color: Theme.window
    border.color: Theme.borderStrong
    // Over the strips: the clicks stop here.
    MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: (w) => { w.accepted = true } }

    component Bar: Item {
        id: bar
        property string label
        property double level: -200
        property string text
        property string tag
        width: parent.width
        height: 26
        Text {
            id: barLabel
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            width: 70
            text: bar.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {
            anchors { left: barLabel.right; right: valueText.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            height: 10; radius: 3
            color: Theme.sunken
            Rectangle {
                width: parent.width * screen.fraction(bar.level)
                height: parent.height; radius: 3
                visible: screen.live && bar.level > -199
                color: screen.toneOf(bar.level)
            }
            // The target, as a tick.
            Rectangle { x: parent.width * screen.fraction(screen.target); width: 2; height: parent.height + 6; y: -3; color: Theme.text }
        }
        Text {
            id: valueText
            objectName: bar.tag
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: 52
            horizontalAlignment: Text.AlignRight
            text: screen.live ? bar.text : "—"
            color: screen.live ? Theme.text : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold; features: { "tnum": 1 } }
        }
    }

    // A centre-zero bar: the mark sits left or right of the middle.
    component Centre: Item {
        id: cb
        property string label
        property double value: 0      // -1 .. +1 across the bar
        property bool valid: false
        property string text
        property string leftText: "L"
        property string rightText: "R"
        property string tag
        property color tone: Theme.accent
        width: parent.width
        height: 46
        Text {
            text: cb.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            objectName: cb.tag
            anchors.right: parent.right
            text: screen.live && cb.valid ? cb.text : "—"
            color: screen.live && cb.valid ? Theme.text : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold; features: { "tnum": 1 } }
        }
        Rectangle {
            id: track
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 12 }
            height: 8; radius: 3
            color: Theme.sunken
            Rectangle {
                visible: screen.live && cb.valid
                x: cb.value < 0 ? parent.width / 2 + cb.value * parent.width / 2 : parent.width / 2
                width: Math.max(2, Math.abs(cb.value) * parent.width / 2)
                height: parent.height; radius: 3
                color: cb.tone
            }
            Rectangle { x: parent.width / 2 - 1; width: 2; height: parent.height + 4; y: -2; color: Theme.textSecondary }
        }
        Text { anchors { left: parent.left; bottom: parent.bottom }
               text: cb.leftText; color: Theme.textTertiary; font { family: Theme.fontFamily; pixelSize: Theme.textCaption } }
        Text { anchors { right: parent.right; bottom: parent.bottom }
               text: cb.rightText; color: Theme.textTertiary; font { family: Theme.fontFamily; pixelSize: Theme.textCaption } }
    }

    Text {
        x: Theme.space3; y: Theme.space2
        text: "LOUDNESS"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 1; weight: Font.DemiBold }
    }
    SButton {
        id: closeButton
        objectName: "loudnessScreenClose"
        anchors { right: parent.right; top: parent.top; margins: Theme.space2 }
        text: "×"; implicitWidth: 22; implicitHeight: 22; bold: false
        onClicked: screen.loudness.screenOpen = false
    }
    // The goniometer, the history and the alarms live in the monitor window.
    SButton {
        objectName: "loudnessScreenMonitor"
        anchors { right: closeButton.left; rightMargin: Theme.space2; verticalCenter: closeButton.verticalCenter }
        text: "Sonora Loudness…"; implicitHeight: 22; fontPx: Theme.textCaption; bold: false
        onClicked: { screen.loudness.screenOpen = false; screen.monitorRequested() }
    }

    // --- the radar -------------------------------------------------------------
    Item {
        id: radarBox
        anchors { left: parent.left; top: parent.top; bottom: periodRow.top
                  leftMargin: Theme.space3; topMargin: 28; bottomMargin: Theme.space2 }
        width: Math.min(height, parent.width * 0.5)
        Canvas {
            id: radar
            objectName: "loudnessRadar"
            anchors.fill: parent
            renderTarget: Canvas.Image
            Connections {
                target: screen.loudness
                function onHistoryChanged() { radar.requestPaint() }
                function onTargetChanged() { radar.requestPaint() }
            }
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const w = width, h = height, cx = w / 2, cy = h / 2
                const R = Math.min(w, h) / 2 - 2, r0 = R * 0.22
                const cells = 240
                const levels = screen.loudness.radarLevels(screen.periodSec, cells)
                const step = 2 * Math.PI / cells
                // The well and the target ring (and its tolerance band).
                ctx.fillStyle = Theme.sunken
                ctx.beginPath(); ctx.arc(cx, cy, R, 0, 2 * Math.PI); ctx.fill()
                const ringAt = (lufs) => r0 + (R - r0) * screen.fraction(lufs)
                ctx.fillStyle = Qt.rgba(Theme.toneWithin.r, Theme.toneWithin.g, Theme.toneWithin.b, 0.16)
                ctx.beginPath()
                ctx.arc(cx, cy, ringAt(screen.target + screen.tol), 0, 2 * Math.PI)
                ctx.arc(cx, cy, ringAt(screen.target - screen.tol), 0, 2 * Math.PI, true)
                ctx.fill()
                // The cells: newest last, ending at the top, clockwise.
                for (let i = 0; i < cells; ++i) {
                    const lv = levels[i]
                    if (!(lv > -199)) continue
                    const a0 = -Math.PI / 2 + (i + 1 - cells) * step + 2 * Math.PI
                    ctx.fillStyle = screen.toneOf(lv)
                    ctx.beginPath()
                    ctx.arc(cx, cy, ringAt(lv), a0, a0 + step * 1.05)
                    ctx.arc(cx, cy, r0, a0 + step * 1.05, a0, true)
                    ctx.closePath()
                    ctx.fill()
                }
                ctx.strokeStyle = Theme.text; ctx.lineWidth = 1.5
                ctx.beginPath(); ctx.arc(cx, cy, ringAt(screen.target), 0, 2 * Math.PI); ctx.stroke()
                ctx.strokeStyle = Theme.borderStrong; ctx.lineWidth = 1
                ctx.beginPath(); ctx.arc(cx, cy, r0, 0, 2 * Math.PI); ctx.stroke()
                ctx.beginPath(); ctx.moveTo(cx, cy - r0); ctx.lineTo(cx, cy - R); ctx.stroke()
            }
        }
        Text {
            anchors.centerIn: parent
            text: screen.live ? screen.loudness.integratedText : "—"
            color: screen.live ? Theme.text : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold; features: { "tnum": 1 } }
        }
    }
    Row {
        id: periodRow
        anchors { left: radarBox.left; bottom: stereo.top; bottomMargin: Theme.space2 }
        spacing: 2
        Text { text: "History"; color: Theme.textTertiary; anchors.verticalCenter: parent.verticalCenter
               font { family: Theme.fontFamily; pixelSize: Theme.textCaption } }
        Repeater {
            model: [60, 180, 600, 1800]
            SButton {
                required property int modelData
                objectName: "loudnessPeriod" + modelData
                text: modelData < 600 ? (modelData / 60) + " min" : (modelData / 60) + " min"
                implicitHeight: 20; fontPx: Theme.textCaption; bold: false
                active: screen.periodSec === modelData
                onClicked: { screen.periodSec = modelData; radar.requestPaint() }
            }
        }
    }

    // --- the numbers -----------------------------------------------------------
    Column {
        id: numbers
        anchors { left: radarBox.right; right: parent.right; top: parent.top
                  leftMargin: Theme.space4; rightMargin: Theme.space3; topMargin: 28 }
        spacing: Theme.space1
        Text {
            objectName: "loudnessScreenIntegrated"
            text: screen.live ? screen.loudness.integratedText : "—"
            color: !screen.live ? Theme.textTertiary : screen.loudness.verdict === 2 ? Theme.caution : Theme.text
            font { family: Theme.fontFamily; pixelSize: 44; weight: Font.DemiBold; features: { "tnum": 1 } }
        }
        Text {
            text: "INTEGRATED LUFS" + (screen.loudness.deltaText.length > 0
                  ? "   " + screen.loudness.deltaText + (screen.loudness.verdict === 1 ? "  on target" : "  off target") : "")
            color: screen.loudness.verdict === 1 ? Theme.accent : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; letterSpacing: 1 }
        }
        Item { width: 1; height: Theme.space2 }
        Bar { label: "Momentary"; tag: "loudnessScreenMomentary"; level: screen.loudness.momentary; text: screen.loudness.momentaryText }
        Bar { label: "Short-term"; tag: "loudnessScreenShort"; level: screen.loudness.shortTerm; text: screen.loudness.shortTermText }
        Row {
            spacing: Theme.space4
            Text { text: "Range  " + screen.loudness.rangeText + " LU"; color: Theme.textSecondary
                   font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } } }
            Text { text: "True peak  " + screen.loudness.truePeakText + " dBTP"
                   color: screen.loudness.truePeakOver ? Theme.alarm : Theme.textSecondary
                   font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 }
                          weight: screen.loudness.truePeakOver ? Font.Bold : Font.Normal } }
        }
        Row {
            spacing: Theme.space4
            Text { text: "Max M  " + screen.loudness.maxMomentaryText; color: Theme.textTertiary
                   font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } } }
            Text { text: "Max S  " + screen.loudness.maxShortTermText; color: Theme.textTertiary
                   font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } } }
        }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: "Target: " + screen.loudness.targetText + (screen.loudness.ceilingText.length > 0 ? "   " + screen.loudness.ceilingText : "")
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Flow {
            width: parent.width
            spacing: 2
            Repeater {
                model: screen.loudness.presets
                SButton {
                    required property int index
                    required property var modelData
                    objectName: "loudnessScreenPreset" + index
                    text: modelData.label
                    implicitHeight: 22; fontPx: Theme.textCaption; bold: false
                    active: screen.loudness.preset === index
                    onClicked: screen.loudness.preset = screen.loudness.preset === index ? -1 : index
                }
            }
            SButton {
                objectName: "loudnessScreenReset"
                text: "Reset"
                implicitHeight: 22; fontPx: Theme.textCaption; bold: false
                available: screen.loudness.canReset
                onClicked: screen.loudness.reset()
            }
        }
    }

    // --- the stereo image -------------------------------------------------------
    Column {
        id: stereo
        objectName: "loudnessStereo"
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom
                  leftMargin: Theme.space3; rightMargin: Theme.space3; bottomMargin: Theme.space3 }
        spacing: Theme.space1
        Centre {
            label: "Balance  L / R"; tag: "loudnessBalanceLr"
            valid: screen.loudness.correlation <= 1.0
            value: Math.max(-1, Math.min(1, screen.loudness.balanceLr / 12))
            text: (screen.loudness.balanceLr > 0 ? "R " : screen.loudness.balanceLr < 0 ? "L " : "") + Math.abs(screen.loudness.balanceLr).toFixed(1) + " dB"
        }
        Centre {
            label: "Balance  Mid / Side"; tag: "loudnessBalanceMs"
            leftText: "MID"; rightText: "SIDE"
            valid: screen.loudness.balanceMs > -199
            // Equal mid and side is the middle; wider than that leans to SIDE.
            value: Math.max(-1, Math.min(1, (screen.loudness.balanceMs + 6) / 18))
            text: (screen.loudness.balanceMs > 0 ? "+" : "") + screen.loudness.balanceMs.toFixed(1) + " dB"
            tone: Theme.accent
        }
        Centre {
            label: "Correlation"; tag: "loudnessCorrelation"
            leftText: "−1  out of phase"; rightText: "+1  mono"
            valid: screen.loudness.correlation <= 1.0
            value: screen.loudness.correlation <= 1.0 ? screen.loudness.correlation : 0
            text: (screen.loudness.correlation > 0 ? "+" : "") + screen.loudness.correlation.toFixed(2)
            tone: screen.loudness.correlation < 0 ? Theme.alarm : screen.loudness.correlation < 0.2 ? Theme.caution : Theme.toneWithin
        }
    }
}
