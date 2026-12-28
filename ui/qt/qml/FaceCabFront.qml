// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet's front: as many speakers as it has, the grille on demand, and
// the microphone on the first of them; under it the side view, for how far it
// stands from the cloth. A drag moves the microphone freely; letting go sets
// "position" to the nearest offered place by radius (on the front) or
// "distance" (in the side view). Both restart the response, so they are set
// once, on release. An older cabinet (`cabinet.shape` false) has no distance.
import QtQuick
import Sonora

Item {
    id: front
    required property FaceBridge face
    required property var spec
    property var cabinet: null
    // "position" choices offered, centre outwards.
    property var spotOrder: []
    property bool grille: false
    // Which parameters the microphone's place and distance are: AS Cab's own
    // unless the owner says (AS Amp's are cab_*).
    property var ids: ({ position: "position", distance: "distance" })
    // The microphone, as a number of the catalogue: resolved by the owner.
    property int mic: Math.max(0, face.now("mic").step)
    // false: no microphone, no places and no side view.
    property bool miked: true
    // For an owner that draws the front smaller than its design size.
    property real wordScale: 1

    readonly property bool shaped: cabinet !== null && cabinet.shape === true
    // The catalogue's sizes are proportions: as large as the room allows.
    readonly property real unit: cabinet === null ? 0 : Math.min(396 / cabinet.width, 366 / cabinet.height, 0.47)
    readonly property real boxWidth: cabinet === null ? 0 : cabinet.width * unit
    readonly property real boxHeight: cabinet === null ? 0 : cabinet.height * unit
    readonly property real boxX: 222 - boxWidth / 2
    readonly property real boxY: 62
    // The miked speaker, the first.
    readonly property real speakerX: cabinet === null ? 0 : boxX + cabinet.speakers[0].x * boxWidth
    readonly property real speakerY: cabinet === null ? 0 : boxY + cabinet.speakers[0].y * boxHeight
    readonly property real speakerRadius: cabinet === null ? 0 : cabinet.speakers[0].radius * boxWidth
    // The places lie along one radius, down and to the right.
    function spotX(radius) { return speakerX + radius * speakerRadius * Math.SQRT1_2 }
    function spotY(radius) { return speakerY + radius * speakerRadius * Math.SQRT1_2 }
    readonly property int position: Math.max(0, face.now(ids.position).step)
    readonly property real spotRadius: position < spec.cabinets.spots.length ? spec.cabinets.spots[position].radius : 0
    // Side view: the cloth's x, and design pixels a centimetre.
    readonly property real clothX: 66
    readonly property real perCm: 2.6

    function nearest(x, y) {
        const q = Math.hypot(x - speakerX, y - speakerY) / speakerRadius
        const spots = spec.cabinets.spots
        return spotOrder.reduce((best, i) => Math.abs(spots[i].radius - q) < Math.abs(spots[best].radius - q) ? i : best,
                                spotOrder[0])
    }
    function stepSpot(by) {
        const at = spotOrder.indexOf(position)
        const next = Math.max(0, Math.min(spotOrder.length - 1, at + by))
        if (next !== at) face.pick(ids.position, spotOrder[next])
    }
    function setDistance(cm) {
        const to = Math.max(0, Math.min(1, cm / spec.cabinets.maxDistance))
        if (to === face.now(ids.distance).position) return
        face.begin()
        face.move(ids.distance, to)
        face.end()
    }

    objectName: "faceCabFront"
    width: 446
    height: 560

    // The box, its baffle, and the lean of a slanted one.
    Rectangle {
        x: front.boxX; y: front.boxY; width: front.boxWidth; height: front.boxHeight
        radius: 10
        color: "#1b1a19"
        border.color: "#000000"
        border.width: 2
        Rectangle {
            anchors { fill: parent; margins: 10 }
            radius: 4
            color: "#0e0d0c"
            border.color: "#cdb066"
            border.width: 2
        }
        Rectangle {
            visible: front.cabinet !== null && front.cabinet.slanted === true
            x: 12; y: parent.height / 2; width: parent.width - 24; height: 2
            color: "#4d4a46"
        }
    }

    Repeater {
        model: front.cabinet === null ? [] : front.cabinet.speakers
        Item {
            id: cone
            required property int index
            required property var modelData
            readonly property real r: modelData.radius * front.boxWidth
            objectName: "faceCabSpeaker_" + index
            x: front.boxX + modelData.x * front.boxWidth - r
            y: front.boxY + modelData.y * front.boxHeight - r
            width: 2 * r
            height: 2 * r
            Rectangle { anchors.fill: parent; radius: width / 2; color: "#6d7075"; border.color: "#2a2b2e" }
            Repeater {
                model: [0.89, 0.82, 0.6, 0.29]
                Rectangle {
                    required property int index
                    required property var modelData
                    anchors.centerIn: parent
                    width: cone.width * modelData; height: width; radius: width / 2
                    color: ["#18171a", "#2b2826", "#2b2826", "#141316"][index]
                    border.color: index >= 2 ? "#4a474d" : "transparent"
                }
            }
        }
    }

    // The grille cloth, when fitted.
    Item {
        objectName: "faceCabCloth"
        x: front.boxX + 12; y: front.boxY + 12
        width: Math.max(0, front.boxWidth - 24); height: Math.max(0, front.boxHeight - 24)
        visible: front.grille
        Rectangle { anchors.fill: parent; color: "#1d1b19"; opacity: 0.86 }
        Repeater {
            model: Math.floor(parent.width / 7)
            Rectangle {
                required property int index
                x: 3 + index * 7; width: 1; height: parent ? parent.height : 0
                color: "#60000000"
            }
        }
        Repeater {
            model: Math.floor(parent.height / 7)
            Rectangle {
                required property int index
                y: 3 + index * 7; height: 1; width: parent ? parent.width : 0
                color: "#40ffffff"
                opacity: 0.3
            }
        }
    }

    // The places the microphone settles on.
    Repeater {
        model: front.cabinet === null || !front.miked ? [] : front.spotOrder
        Rectangle {
            required property var modelData
            readonly property real q: front.spec.cabinets.spots[modelData].radius
            x: front.spotX(q) - 3; y: front.spotY(q) - 3
            width: 6; height: 6; radius: 3
            color: front.position === modelData ? "#e8a13a" : "#ffffff"
            opacity: 0.8
        }
    }

    Item {
        id: hand
        objectName: "faceCabMic"
        // Where a drag holds it; NaN: at its place.
        property real dragX: NaN
        property real dragY: NaN
        readonly property real atX: isNaN(dragX) ? front.spotX(front.spotRadius) : dragX
        readonly property real atY: isNaN(dragY) ? front.spotY(front.spotRadius) : dragY
        visible: front.cabinet !== null && front.miked
        x: atX - width / 2
        y: atY - height / 2
        width: 40; height: 40
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: "Microphone position"
        Accessible.description: front.face.now(front.ids.position).text
        Keys.onLeftPressed: front.stepSpot(-1)
        Keys.onUpPressed: front.stepSpot(-1)
        Keys.onRightPressed: front.stepSpot(1)
        Keys.onDownPressed: front.stepSpot(1)

        // The stand's arm.
        Rectangle {
            x: parent.width / 2 - 1.5; y: parent.height / 2
            width: 3; height: 70
            color: "#c9ccd1"
            transformOrigin: Item.Top
            rotation: 36
        }
        // Small dynamic, ribbon, large dynamic, condenser: MicKind's order.
        Rectangle {
            anchors.centerIn: parent
            width: [24, 18, 26, 30][Math.min(3, front.mic)]
            height: [24, 40, 32, 30][Math.min(3, front.mic)]
            radius: [12, 8, 6, 15][Math.min(3, front.mic)]
            color: ["#3b3d42", "#8c8f96", "#2f3136", "#9a9da4"][Math.min(3, front.mic)]
            border.color: hand.activeFocus ? "#e8a13a" : "#e2e4e8"
            border.width: 2
            Rectangle {
                anchors.centerIn: parent
                width: parent.width * 0.5; height: front.mic === 1 ? 2 : width
                radius: width / 2
                color: front.mic === 1 ? "#3b3d42" : "#7b7e85"
            }
        }
        MouseArea {
            objectName: "faceCabMicArea"
            anchors.fill: parent
            preventStealing: true
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            property point from
            // From the pointer to the microphone's centre, so it does not jump.
            property point grab
            onPressed: (m) => {
                hand.forceActiveFocus()
                if (m.modifiers & Qt.AltModifier) { front.face.reset(front.ids.position); return }
                from = mapToItem(front, m.x, m.y)
                grab = Qt.point(hand.atX - from.x, hand.atY - from.y)
            }
            onPositionChanged: (m) => {
                const p = mapToItem(front, m.x, m.y)
                if (isNaN(hand.dragX) && Math.hypot(p.x - from.x, p.y - from.y) < 3) return
                hand.dragX = Math.max(front.boxX, Math.min(front.boxX + front.boxWidth, p.x + grab.x))
                hand.dragY = Math.max(front.boxY, Math.min(front.boxY + front.boxHeight, p.y + grab.y))
            }
            onReleased: {
                if (isNaN(hand.dragX)) return
                const to = front.nearest(hand.dragX, hand.dragY)
                hand.dragX = NaN
                hand.dragY = NaN
                if (to !== front.position) front.face.pick(front.ids.position, to)
            }
            onCanceled: { hand.dragX = NaN; hand.dragY = NaN }
        }
    }

    // Side view: the speaker, the cloth, and the microphone at its distance.
    Item {
        visible: front.shaped && front.miked
        Text {
            x: 24; y: 452
            text: "SIDE VIEW"
            color: "#a9a69e"
            font { family: Theme.fontFamily; pixelSize: 10 * front.wordScale; weight: Font.Bold }
        }
        Rectangle { x: 24; y: 478; width: 16; height: 60; color: "#2b2a28"; border.color: "#6d7075" }
        Rectangle { x: 40; y: 484; width: 16; height: 48; radius: 3; color: "#55585e" }
        Rectangle { x: front.clothX - 2; y: 474; width: 2; height: 68; color: "#cdb066" }
        Rectangle {
            id: side
            objectName: "faceCabSideMic"
            // Centimetres while dragged; NaN: at the parameter.
            property real drag: NaN
            readonly property real cm: isNaN(drag) ? front.face.now(front.ids.distance).position * front.spec.cabinets.maxDistance
                                                   : drag
            x: front.clothX + cm * front.perCm
            y: 500
            width: 34; height: 16; radius: 6
            color: "#c9ccd1"
            border.color: activeFocus ? "#e8a13a" : "#1c1d21"
            activeFocusOnTab: true
            Accessible.role: Accessible.Slider
            Accessible.name: "Microphone distance"
            Accessible.description: front.face.now(front.ids.distance).text
            Keys.onLeftPressed: front.setDistance(cm - 1)
            Keys.onRightPressed: front.setDistance(cm + 1)
            MouseArea {
                anchors { fill: parent; margins: -4 }
                preventStealing: true
                cursorShape: Qt.SizeHorCursor
                property real grab
                onPressed: (m) => {
                    side.forceActiveFocus()
                    if (m.modifiers & Qt.AltModifier) { front.face.reset(front.ids.distance); return }
                    grab = side.x - mapToItem(front, m.x, m.y).x
                }
                onPositionChanged: (m) => {
                    const x = mapToItem(front, m.x, m.y).x + grab
                    side.drag = Math.max(0, Math.min(front.spec.cabinets.maxDistance, (x - front.clothX) / front.perCm))
                }
                onReleased: {
                    if (isNaN(side.drag)) return
                    const to = side.drag
                    side.drag = NaN
                    front.setDistance(to)
                }
                onCanceled: side.drag = NaN
            }
        }
    }
}
