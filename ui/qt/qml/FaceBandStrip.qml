// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second unit of a rack faceplate whose bands have more controls than a
// column can hold (ADR-0396, FaceRack::detail): one band at a time, with what
// it does besides its frequency, gain and Q. The band is the one picked on the
// response graph, and the tabs here pick it too, so the graph, its key and this
// strip are always on the same band.
//
// spec: InsertModel.panelFaceSpec, of which it reads the paint, `tabs`
// ([{band, tag, name, meter}]) and `detail` (controls as the rack's, `column`
// being the place on the strip).
import QtQuick
import Sonora

FacePanel {
    id: strip
    required property FaceBridge face
    required property var spec
    // The band picked on the graph, 0 none: then the first one with a gain.
    property int selectedBand: 0
    signal bandPicked(int number)

    readonly property var tabs: spec.tabs !== undefined ? spec.tabs : []
    readonly property var detail: spec.detail !== undefined ? spec.detail : []
    readonly property var nodes: face.inserts !== null ? face.inserts.panelNodes : []
    function nodeOf(band) { return nodes.find(n => n.number === band) ?? null }
    // With no band picked, the one that is working: opened on the low shelf, a
    // panel whose bell 3 is dynamic showed nothing moving. Chosen when the
    // insert opens and not again, so a range turned to 0 does not change band.
    property int preferred: 0
    readonly property string slotKey: face.inserts !== null ? face.inserts.panelTrack + ":" + face.inserts.panelSlot : ""
    function prefer() {
        const t = tabs.find(t => { const n = nodeOf(t.band); return n !== null && n.dynMeter !== "" && !n.bypassed })
        preferred = t !== undefined ? t.band : 0
    }
    // Later: the insert's nodes follow its slot.
    onSlotKeyChanged: Qt.callLater(prefer)
    Component.onCompleted: Qt.callLater(prefer)
    readonly property var tab: {
        let first = null
        const wanted = selectedBand > 0 ? selectedBand : preferred
        for (const t of tabs) {
            if (t.band === wanted) return t
            if (first === null && t.meter !== "") first = t
        }
        return first !== null ? first : ({ band: 0, tag: "", name: "", meter: "" })
    }
    readonly property var shown: detail.filter(c => c.band === tab.band)
    // The bands listened to: what plays is then not the mix, which has to be
    // said whichever band is picked.
    readonly property var listened: tabs.filter(t => listening(t.band))
    function listening(band) {
        return detail.some(c => c.band === band && c.kind === "T" && face.now(c.key).step === 1)
    }
    function bandInk(band) { return band > 0 ? Theme["graphBand" + ((band - 1) % 8)] : ink }
    readonly property var places: [300, 400, 500, 590, 680, 770, 845]
    readonly property int hub: 58

    objectName: "faceBandStrip"
    height: 168
    paintTop: spec.top
    paintBottom: spec.bottom
    ink: spec.ink
    finish: spec.finish !== undefined ? spec.finish : "paint"

    Text {
        objectName: "faceBandName"
        x: 40; y: 10
        text: strip.tab.name.toUpperCase()
        color: strip.bandInk(strip.tab.band)
        font { family: Theme.fontFamily; pixelSize: 13; weight: Font.Black; letterSpacing: 1.4 }
    }
    Repeater {
        model: strip.tabs
        Rectangle {
            id: tabKey
            required property int index
            required property var modelData
            readonly property bool picked: modelData.band === strip.tab.band
            objectName: "faceBandTab_" + modelData.band
            x: 40 + (index % 4) * 46
            y: 32 + Math.floor(index / 4) * 26
            width: 42; height: 22; radius: 3
            color: picked ? strip.bandInk(modelData.band) : "#40000000"
            border { width: strip.listening(modelData.band) ? 2 : 1
                     color: strip.listening(modelData.band) ? Theme.solo : strip.bandInk(modelData.band) }
            Accessible.role: Accessible.Button
            Accessible.name: modelData.name
            Text {
                anchors.centerIn: parent
                text: tabKey.modelData.tag
                color: tabKey.picked ? "#101214" : strip.ink
                font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
            }
            // How much of its range each band is using now, whichever is picked.
            Rectangle {
                objectName: "faceBandTabMoved_" + tabKey.modelData.band
                readonly property var node: strip.nodeOf(tabKey.modelData.band)
                readonly property var now: node !== null && node.dynMeter !== "" && !node.bypassed
                                           ? strip.face.meterValues[node.dynMeter] : undefined
                visible: now !== undefined && now.valid === true && Math.abs(now.value) >= 0.1
                x: 2; y: parent.height - 4; height: 3
                width: visible ? (parent.width - 4) * Math.min(1, Math.abs(now.value / node.range)) : 0
                color: Theme.alarm
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: strip.bandPicked(tabKey.modelData.band)
            }
        }
    }
    Text {
        objectName: "faceBandListening"
        x: 40; y: 90
        visible: strip.listened.length > 0
        text: "LISTENING TO " + strip.listened.map(t => t.tag).join(", ")
        color: Theme.solo
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 0.6 }
    }

    // The controls that make the band dynamic, and under them what passes the
    // threshold and how far the band has gone.
    BandDynamicsView {
        objectName: "faceBandDynamics"
        x: 300; y: 122
        width: 570; px: 11
        visible: shown && strip.tab.meter !== ""
        band: strip.nodeOf(strip.tab.band)
        values: strip.face.meterValues
        ink: strip.ink
        tint: strip.bandInk(strip.tab.band)
    }
    Text {
        objectName: "faceBandMoved"
        x: 635 - width / 2; y: 10
        visible: strip.tab.meter !== ""
        text: "DYNAMIC"
        color: strip.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1.2; features: { "tnum": 1 } }
    }

    Repeater {
        model: strip.shown
        Item {
            id: slot
            required property var modelData
            x: strip.places[Math.max(0, Math.min(strip.places.length - 1, modelData.column))]
            y: strip.hub
            Loader {
                sourceComponent: slot.modelData.kind === "T" ? toggle : slot.modelData.kind === "S" ? selector : knob
            }
            Component {
                id: knob
                Item {
                    FaceKnob {
                        face: strip.face; param: slot.modelData.key
                        x: -size / 2; y: -size / 2
                        look: "mini"; size: 30; ticks: false
                        ink: strip.ink
                    }
                    Text {
                        x: -width / 2; y: 20
                        text: slot.modelData.label
                        color: strip.bandInk(slot.modelData.band)
                        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.2 }
                    }
                    Text {
                        objectName: "faceValue_" + slot.modelData.key
                        x: -width / 2; y: 33
                        width: 84
                        horizontalAlignment: Text.AlignHCenter
                        text: strip.face.now(slot.modelData.key).text
                        color: strip.ink
                        font { family: Theme.fontFamily; pixelSize: 10; features: { "tnum": 1 } }
                    }
                }
            }
            Component {
                id: selector
                Item {
                    FaceSelector {
                        face: strip.face; param: slot.modelData.key
                        size: 30
                        x: -size / 2; y: -size / 2
                        marks: slot.modelData.marks; spread: slot.modelData.marks.length > 3 ? 112 : 70
                        ink: strip.ink; markPx: 9
                    }
                    Text {
                        x: -width / 2; y: 24
                        text: slot.modelData.label
                        color: strip.bandInk(slot.modelData.band)
                        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.2 }
                    }
                }
            }
            Component {
                id: toggle
                FaceToggle {
                    face: strip.face; param: slot.modelData.key
                    x: -width / 2; y: -27
                    mini: true
                    downLabel: slot.modelData.label; ink: strip.bandInk(slot.modelData.band); labelPx: 9
                }
            }
        }
    }
}
