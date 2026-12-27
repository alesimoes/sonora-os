// SPDX-License-Identifier: GPL-3.0-or-later
//
// The controls of the band picked on AS Stereo Lock's panel, in the order
// the sound goes through them: CENTRE (left against right), NARROW (the
// sides), the speed of both, and COMPRESS. Under the old law (ADR-0388) the
// controls it does not read are replaced by the button that converts the
// insert, one undo step.
import QtQuick
import Sonora

Item {
    id: ed
    required property FaceBridge face
    required property StereoLockMath math
    required property int band
    required property string title
    required property bool oldLaw
    property bool linked: false
    property color ink: "#efe6c8"
    signal linkClicked()
    function key(what) { return math.bandKey(band, what) }

    // The global ATTACK and RELEASE and each band's AMOUNT, onto what the new
    // law reads; the law last. Moves only: a picked step would end the gesture.
    function convert() {
        const attack = math.convertedAttack(face.now("attack").position)
        const release = math.convertedRelease(face.now("release").position)
        const amounts = []
        for (let b = 0; b < 6; ++b) amounts.push(face.now(math.bandKey(b, "amount")).position)
        face.begin()
        for (let b = 0; b < 6; ++b) {
            face.inserts.paramPosition(math.bandKey(b, "attack"), attack)
            face.inserts.paramPosition(math.bandKey(b, "release"), release)
            face.inserts.paramPosition(math.bandKey(b, "bal_depth"), 1)
            face.inserts.paramPosition(math.bandKey(b, "depth"), amounts[b] > 0 ? 1 : 0)
            face.inserts.paramPosition(math.bandKey(b, "range"), math.convertedRange(amounts[b]))
        }
        face.inserts.paramPosition("law", 1)
        face.end()
    }

    objectName: "stereoLockEditor"
    width: 1104; height: 136

    Rectangle { anchors.fill: parent; radius: 3; color: "#1b2328"; border.color: "#3fd0c4" }

    component Section: Item {
        property string name: ""
        height: 136
        Rectangle { x: 0; y: 8; width: 1; height: 120; color: "#34424a" }
        Text {
            x: 10; y: 10; text: parent.name; color: "#3fd0c4"
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; letterSpacing: 1 }
        }
    }

    Text {
        objectName: "stereoLockEditorTitle"
        x: 10; y: 10; width: 116; wrapMode: Text.WordWrap
        text: ed.title; color: ed.ink
        font { family: Theme.fontFamily; pixelSize: 12; weight: Font.Bold }
    }
    FaceStereoLockSwitch {
        objectName: "stereoLockLink"
        face: ed.face
        x: 10; y: 98; width: 110
        name: "Link bands"; hostId: "link"
        lit: ed.linked
        textOn: "LINKED"; textOff: "LINK BANDS"; ink: ed.ink
        hint: "While lit, a band control you move moves in all six bands"
        onFlipped: ed.linkClicked()
    }

    Section {
        name: "CENTRE"
        x: 130; width: 160
        FaceStereoLockSwitch {
            face: ed.face; param: ed.key("balance")
            x: 82; y: 6; width: 66; height: 22
            textOn: "ON"; textOff: "OFF"; ink: ed.ink
        }
        FaceStereoLockKnob {
            visible: !ed.oldLaw
            face: ed.face; param: ed.key("bal_depth"); label: "DEPTH"; cx: 44; y: 50
            marks: ["0", "50", "100"]; ink: ed.ink
        }
        FaceStereoLockKnob {
            face: ed.face; param: ed.key("max"); label: "MAX SHIFT"; cx: 118; y: 50
            marks: ["0", "3", "6"]; ink: ed.ink
        }
    }
    Section {
        name: "NARROW"
        x: 290; width: 234
        FaceStereoLockKnob {
            face: ed.face; param: ed.key("target"); label: "KEEP ABOVE"; cx: 44; y: 50
            marks: ["0", "0.5", ".95"]; ink: ed.ink
        }
        FaceStereoLockKnob {
            face: ed.face; param: ed.key(ed.oldLaw ? "amount" : "depth"); label: ed.oldLaw ? "AMOUNT" : "DEPTH"; cx: 120; y: 50
            marks: ["0", "50", "100"]; ink: ed.ink
        }
        FaceStereoLockKnob {
            visible: !ed.oldLaw
            face: ed.face; param: ed.key("range"); label: "MAX CUT"; cx: 194; y: 50
            marks: ["0", "9", "18"]; ink: ed.ink
        }
    }
    Section {
        name: ed.oldLaw ? "OLD LAW" : "SPEED"
        x: 524; width: 160
        FaceStereoLockKnob {
            visible: !ed.oldLaw
            face: ed.face; param: ed.key("attack"); label: "ATTACK"; cx: 44; y: 50
            marks: ["10", "220", "5k"]; ink: ed.ink
        }
        FaceStereoLockKnob {
            visible: !ed.oldLaw
            face: ed.face; param: ed.key("release"); label: "RELEASE"; cx: 118; y: 50
            marks: ["50", "700", "10k"]; ink: ed.ink
        }
        Text {
            visible: ed.oldLaw
            x: 10; y: 32; width: 142; wrapMode: Text.WordWrap
            text: "Sounds as the session was saved. Converting changes the sound; undo brings it back."
            color: "#b3ab92"
            font { family: Theme.fontFamily; pixelSize: 11 }
        }
        Rectangle {
            id: button
            objectName: "stereoLockConvert"
            visible: ed.oldLaw
            x: 10; y: 100; width: 140; height: 26; radius: 4
            color: press.containsMouse ? "#7ff0e6" : "#3fd0c4"
            activeFocusOnTab: true
            border.color: activeFocus ? "#efe6c8" : "#171d21"
            border.width: activeFocus ? 2 : 1
            Keys.onSpacePressed: ed.convert()
            Keys.onReturnPressed: ed.convert()
            Accessible.role: Accessible.Button
            Accessible.name: "Convert to the new law"
            Text {
                anchors.centerIn: parent
                text: "CONVERT TO NEW"; color: "#10161a"
                font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
            }
            MouseArea {
                id: press
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: ed.convert()
            }
        }
    }
    Section {
        id: comp
        name: "COMPRESS"
        x: 684; width: 420
        FaceStereoLockChoice {
            face: ed.face; param: ed.key("comp")
            x: 100; y: 6
            words: ["OFF", "MID", "SIDE", "BOTH"]; ink: ed.ink
        }
        Repeater {
            model: [
                { what: "comp_thr", label: "THRESHOLD", marks: ["-60", "-30", "0"] },
                { what: "comp_ratio", label: "RATIO", marks: ["1", "3", "10"] },
                { what: "comp_att", label: "ATTACK", marks: ["0.5", "10", "200"] },
                { what: "comp_rel", label: "RELEASE", marks: ["20", "200", "2k"] },
                { what: "comp_gain", label: "MAKE-UP", marks: ["0", "6", "12"] }
            ]
            FaceStereoLockKnob {
                required property int index
                required property var modelData
                face: ed.face; param: ed.key(modelData.what); label: modelData.label
                marks: modelData.marks; cx: 48 + 80 * index; y: 50; ink: ed.ink
                opacity: ed.face.now(ed.key("comp")).step > 0 ? 1 : 0.55
            }
        }
    }
}
