// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shelf under every head: what no real one has. The voice list, INPUT,
// GATE, TIGHT, SAG, MIX, OUTPUT, and the cabinet the head is usually heard
// through (spec.cabinets.partners), as words: it changes no other insert.
import QtQuick
import Sonora

Item {
    id: shelf
    required property FaceBridge face
    required property var spec
    readonly property var keys: ["voice", "input", "gate", "tight", "sag", "mix", "output"]

    objectName: "faceHeadShelf"
    width: 900
    height: 74
    // Slice U1 draws it.
}
