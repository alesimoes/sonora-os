// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mini fader of a track's header in the Edit window (out of
// TrackHeader.qml): the track's volume as a bar, ridden sideways (right is
// louder, the Mix fader's drag turned on its side; Ctrl for fine), Alt-click
// for 0 dB. Where the volume lane plays, the bar follows it in the mode's
// colour, as the Mix fader does. `owner` is the EditWindow that owns the
// models.
import QtQuick
import Sonora

Item {
    required property var owner
    required property int track
    height: 10
    id: miniFader
    objectName: "headerFader" + miniFader.track
    readonly property bool laneFader: owner.mixer !== null
                                      && owner.mixer.faderLanes[miniFader.track] === true
    readonly property color laneColour: owner.session.automationModes[miniFader.track] === "Read"
                                        ? Theme.automationRead : Theme.caution
    // The dB that plays: the hand's, the lane's, or the document's.
    readonly property real db: owner.mixer !== null && owner.mixer.rideTrack === miniFader.track
                               && !owner.mixer.rideTrim ? owner.mixer.rideGain
        : laneFader ? owner.mixer.faderLaneGains[miniFader.track]
        : owner.session.gains[miniFader.track] || 0
    readonly property real pos: Math.max(0, Math.min(1, owner.session.faderPosition(db)))
    Rectangle {
        x: 0; y: 3; width: parent.width; height: 4; radius: 2
        color: Theme.sunken; border.color: Theme.borderSubtle
    }
    Rectangle {
        x: 0; y: 3; width: miniFader.pos * parent.width; height: 4; radius: 2
        color: miniFader.laneFader ? miniFader.laneColour : Theme.accent
    }
    Rectangle {
        x: miniFader.pos * (parent.width - width); y: 0; width: 8; height: 10; radius: 2
        color: faderArea.pressed ? Theme.hover : Theme.raised
        border.color: miniFader.laneFader ? miniFader.laneColour : Theme.borderStrong
    }
    MouseArea {
        id: faderArea
        anchors.fill: parent
        property real lastX: 0
        property bool riding: false
        onPressed: (m) => {
            lastX = m.x
            if (m.modifiers & Qt.AltModifier) {
                if (owner.mixer === null || !owner.mixer.refuseFaderEdit(miniFader.track))
                    owner.session.resetGain(miniFader.track, m.modifiers)
            } else if (owner.mixer !== null) {
                riding = true
                owner.mixer.beginRide(miniFader.track, m.modifiers)
            }
        }
        onPositionChanged: (m) => {
            if (!pressed || (m.modifiers & Qt.AltModifier)) return
            const fine = owner.session.fineAdjust(m.modifiers)
            // Right is louder: the Mix fader's drag, turned on its side.
            if (riding) owner.mixer.ride(miniFader.track, lastX - m.x, width, fine)
            else owner.session.faderDrag(miniFader.track, lastX - m.x, width, fine, m.modifiers)
            lastX = m.x
        }
        function finish() {
            if (riding) owner.mixer.endRide(miniFader.track)
            riding = false
        }
        onReleased: finish()
        onCanceled: finish()
        Component.onDestruction: finish()
    }
}
