// SPDX-License-Identifier: GPL-3.0-or-later
//
// The published "response" curve, 20 Hz to 20 kHz and +12 to -36 dB, labelled
// as the model's. `known` false (every point under the scale: cab_model.h,
// kNoCurveDb): no line, and the words that say why.
import QtQuick
import Sonora

Item {
    id: graph
    required property FaceBridge face
    readonly property var curve: face.inserts !== null && face.inserts.panelCurveData["response"] !== undefined
                                 ? face.inserts.panelCurveData["response"] : []
    readonly property bool known: curve.some(db => db > -100)
    objectName: "faceCabCurve"
    // Slice K2 draws it.
}
