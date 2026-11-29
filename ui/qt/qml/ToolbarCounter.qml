// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main counter of the compact toolbar (out of CompactToolbar.qml): the
// position in the format chosen, its caption over it. A click on the digits
// types a position; one beside them cycles the format, as the arrow beside
// Pro Tools' counter does. Its width comes from the font, for the widest
// position and caption of any format. `bar` is the toolbar, for its models.
import QtQuick
import Sonora

Rectangle {
    required property Item bar
    id: counterBox
    objectName: "counterBox"
    // From the font, not a constant: the widest position and the
    // widest caption of any format, so a real display's metrics
    // (DPI, scale, fallback font) cannot spill the digits out.
    readonly property real innerWidth: Math.ceil(Math.max(
        widest.maxValue, widest.maxCaption)) + 4
    width: innerWidth + 12; height: 34
    clip: true
    radius: Theme.radius
    color: Theme.sunken
    border.color: Theme.borderSubtle
    MouseArea { anchors.fill: parent; onClicked: bar.session.cycleMainCounter() }
    // Unseen: the widest text each format can show, in the fonts the
    // counter draws with.
    Item {
        id: widest
        objectName: "counterProbes"
        visible: false
        readonly property var values: ["999|16|999", "00:00:00:00", "9:59:59.999", "999999999999"]
        readonly property var captions: ["BARS|BEATS ▾", "TIMECODE ▾", "MIN:SECS ▾", "SAMPLES ▾"]
        readonly property real maxValue: Math.max(v0.implicitWidth, v1.implicitWidth,
                                                 v2.implicitWidth, v3.implicitWidth)
        readonly property real maxCaption: Math.max(c0.implicitWidth, c1.implicitWidth,
                                                   c2.implicitWidth, c3.implicitWidth)
        component V: Text {
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.Medium; features: { "tnum": 1 } }
        }
        component C: Text {
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; letterSpacing: 0.6 }
        }
        V { id: v0; text: widest.values[0] }
        V { id: v1; text: widest.values[1] }
        V { id: v2; text: widest.values[2] }
        V { id: v3; text: widest.values[3] }
        C { id: c0; text: widest.captions[0] }
        C { id: c1; text: widest.captions[1] }
        C { id: c2; text: widest.captions[2] }
        C { id: c3; text: widest.captions[3] }
    }
    Text {
        id: caption
        objectName: "mainCounterCaption"
        // Open, the caption says what the field takes, or why what
        // was typed is not a position: held under the bar, as it
        // needs room the field has not.
        readonly property bool held: mainCounter.refused || mainCounter.editing
        x: held ? 0 : 6
        y: held ? counterBox.height + Theme.space2 : 0
        width: held ? Math.max(180, implicitWidth + 12) : counterBox.width - 12
        leftPadding: held ? 6 : 0
        height: held ? implicitHeight + Theme.space2 : 13
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        // Last resort on an odd display: shrink, never overflow.
        fontSizeMode: held ? Text.FixedSize : Text.Fit
        minimumPixelSize: 7
        z: 30
        text: mainCounter.refused ? mainCounter.reason
            : mainCounter.editing ? bar.session.counterEntryHint
            : bar.session.mainCounterFormat + " ▾"
        color: mainCounter.refused ? Theme.alarm
             : mainCounter.editing ? Theme.textSecondary : Theme.textTertiary
        font {
            family: Theme.fontFamily; pixelSize: Theme.textCaption; letterSpacing: 0.6
            capitalization: held ? Font.MixedCase : Font.AllUppercase
        }
        Rectangle {
            z: -1
            visible: caption.held
            anchors.fill: parent
            radius: Theme.radius
            color: Theme.raised
            border.color: mainCounter.refused ? Theme.alarm : Theme.borderSubtle
        }
    }
    CounterField {
        id: mainCounter
        objectName: "mainCounter"
        // Under the format caption, the whole width: a position is
        // never cut ("1|2|448", "00:00:00:00").
        anchors { right: parent.right; rightMargin: 6; top: parent.top; topMargin: 14 }
        height: Math.min(counterBox.height - 15, Math.ceil(naturalHeight))
        width: counterBox.width - 12
        fontPx: Theme.textTitle
        shell: bar.shell
        session: bar.session
        // A dead engine's playhead is not current; the counter then
        // shows the insertion point, which is ours.
        text: bar.session.mainCounter
        textColour: bar.shell.recording ? Theme.record : Theme.text
    }
}
