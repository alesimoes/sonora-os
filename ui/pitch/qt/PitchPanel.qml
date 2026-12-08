// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch editor (ADR-0360): the notes of one sung region as bars over a
// piano ruler with the sung and the resulting pitch curves. Drag a bar to move
// the note, shape it in the inspector, correct them all to the key, and Apply
// renders a tuned copy from the original take in one undo step. The panel keeps
// no state of its own: it draws what PitchEditorModel (ui/pitch) says,
// geometry included, and reports gestures as signals.
// A refusal stays in the notice band until the operator dismisses it; with no
// tune support in the engine the editor is replaced by the reason.
import QtQuick
import Sonora

Item {
    id: pitchPanel
    property bool available: false
    property string reason: ""
    property string regionName: ""
    property string status: ""
    property string notice: ""
    property bool tunedBefore: false
    property string warning: ""
    // note_blobs(): { index, x, y, w, h, originY, moved, edited, selected, label }
    property var notes: []
    // Polylines, each [x0, y0, x1, y1, ...].
    property var sungCurves: []
    property var resultCurves: []
    // ruler_rows(): { y, h, name, black }
    property var rows: []
    // The selected note, or { none: true }: { name, found, shift, centre,
    // drift, vibrato, transition, formant, gain, added, rate, depth, delay,
    // attack } with each dial's value in its own unit.
    property var inspector: ({ none: true })
    property var keyNames: []
    property var scaleNames: []
    property int snapMode: 2    // 0 off, 1 semitone, 2 scale
    property int key: 0
    property int scale: 0
    property string keyNote: ""
    property real amount: 100
    property bool canApply: false
    property bool canEdit: false
    property string undoText: ""
    property bool canUndo: false
    readonly property int canvasWidth: 780
    readonly property int canvasHeight: 450

    signal pressedAt(real x, real y)
    signal draggedBy(real dy)
    signal released()
    signal valueMoved(string field, real value)
    signal addVibratoClicked()
    signal nudged(int semitones)
    signal splitClicked()
    signal joinClicked()
    signal snapModeChosen(int mode)
    signal keyChosen(int key)
    signal scaleChosen(int scale)
    signal amountMoved(real percent)
    signal correctClicked()
    signal zoomClicked(int steps)
    signal showAllClicked()
    signal scrolled(real fraction)
    signal playClicked()
    signal stopClicked()
    signal undoClicked()
    signal applyClicked()
    signal resetClicked()
    signal noticeDismissed()
    signal closed()

    // One dial of the inspector. Written out per control, never from a list
    // model: a rebuilt delegate drops the knob under the hand.
    component Dial: Column {
        id: dial
        property string label
        property string value
        property real position: 0
        property real origin: 0
        property bool live: true
        signal turned(real position)
        width: 70
        spacing: 1
        opacity: live ? 1.0 : 0.4
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: dial.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold; letterSpacing: 1 }
        }
        Knob {
            anchors.horizontalCenter: parent.horizontalCenter
            diameter: 38
            enabled: dial.live
            accessibleName: dial.label
            accessibleValue: dial.value
            valueText: dial.value
            position: dial.position
            origin: dial.origin
            defaultPosition: dial.origin
            onMoved: (p) => dial.turned(p)
            onReset: dial.turned(dial.origin)
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: dial.value
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
    }

    visible: false
    anchors.fill: parent
    z: 9

    function show() { visible = true }
    function close() {
        visible = false
        closed()
    }
    function signed(v, digits) {
        const s = Number(v).toFixed(digits)
        return v > 0 ? "+" + s : s
    }

    MouseArea { anchors.fill: parent }
    Rectangle {
        anchors.fill: parent
        color: Theme.shadow
        opacity: 0.45
    }

    Rectangle {
        id: face
        objectName: "pitchPanel"
        anchors.centerIn: parent
        width: 1200
        height: body.implicitHeight + 2 * Theme.space4
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong

        Column {
            id: body
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space2

            // Title strip, as a rack unit's: name left, what it is working on right.
            Item {
                width: parent.width
                height: 26
                Text {
                    id: title
                    anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                    text: "Note Pitch"
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                }
                Text {
                    id: regionLabel
                    anchors { left: title.right; leftMargin: Theme.space3; baseline: title.baseline }
                    text: pitchPanel.regionName
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Rectangle {
                    objectName: "pitchTunedBadge"
                    visible: pitchPanel.tunedBefore
                    anchors { left: regionLabel.right; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                    width: badgeText.implicitWidth + 2 * Theme.space2
                    height: 20
                    radius: 10
                    color: "transparent"
                    border.color: Theme.accent
                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: "Edited from the original take"
                        color: Theme.accent
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                    }
                }
                Text {
                    objectName: "pitchStatus"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    text: pitchPanel.status
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            Text {
                visible: pitchPanel.available
                width: parent.width
                text: pitchPanel.warning.length > 0 ? pitchPanel.warning
                    : "Drag a note up or down, or press Correct to key. Apply makes a tuned copy to listen to; your take is never changed."
                color: pitchPanel.warning.length > 0 ? Theme.caution : Theme.textTertiary
                elide: Text.ElideRight
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }

            // The held notice: a refusal stays until dismissed.
            Rectangle {
                objectName: "pitchNotice"
                visible: pitchPanel.notice.length > 0
                width: parent.width
                height: visible ? Math.max(36, noticeText.implicitHeight + 2 * Theme.space2) : 0
                radius: Theme.radiusSmall
                color: Theme.alarmSurface
                border.color: Theme.caution
                Text {
                    id: noticeText
                    anchors { left: parent.left; right: dismiss.left; margins: Theme.space3; verticalCenter: parent.verticalCenter }
                    wrapMode: Text.Wrap
                    text: pitchPanel.notice
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                SButton {
                    id: dismiss
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "Dismiss"
                    implicitWidth: 76
                    onClicked: pitchPanel.noticeDismissed()
                }
            }

            // No tune support: the reason, and nothing that would pretend to edit.
            Rectangle {
                objectName: "pitchOff"
                visible: !pitchPanel.available
                width: parent.width
                height: visible ? 220 : 0
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.borderSubtle
                Column {
                    anchors.centerIn: parent
                    width: parent.width * 0.6
                    spacing: Theme.space2
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: "Pitch editing is off"
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                    }
                    Text {
                        objectName: "pitchOffReason"
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: pitchPanel.reason
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                }
            }

            Row {
                visible: pitchPanel.available
                spacing: Theme.space3
            //#include "PitchRoll.qml"
            //#include "PitchInspector.qml"
            }

            //#include "PitchScaleBar.qml"

            //#include "PitchActions.qml"
        }
    }
}
