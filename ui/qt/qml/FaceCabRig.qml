// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet a head plays through, inside AS Amp's editor (ADR-0417 sections 7
// and 9), 900 x 330 between the head's front and the shelf: AS Cab's own parts
// (FaceCabFront, FaceCabPlate, FaceCabCurve) over AS Amp's parameters.
//
// Choice 0 of shape, speaker and microphone is "matched": resolved here as
// common/cabinets/rig.h does, and printed as "matched: <name>". With "cab" off
// the microphone and the curve are not drawn, but shape and speaker stay, since
// they still load the power stage, and a line says so.
import QtQuick
import Sonora

Item {
    id: rig
    required property FaceBridge face
    // panelFaceSpec: cabinets (cabinet_catalog_map.h).
    required property var spec
    readonly property var keys: ["cab", "cab_shape", "cab_speaker", "cab_mic", "cab_position", "cab_distance"]

    objectName: "faceCabRig"
    width: 900
    height: 330
    // Slice U2 draws it.
}
