// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the speaker is, from the catalogue: size, power, magnet, impedance,
// resonance, range, sensitivity. A figure without a source is left out.
import QtQuick
import Sonora

Item {
    id: plate
    property var speaker: null
    objectName: "faceCabPlate"
    visible: speaker !== null
    // Slice K2 draws it.
}
