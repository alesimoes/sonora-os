// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet's front: as many speakers as it has, the grille lifted on
// demand, and the microphone on the first of them. Dragging the microphone
// moves it freely; letting go sets "position" to the nearest of the
// catalogue's places by radius, and dragging it away from the cloth sets
// "distance". Both restart the response, so they are set once, on release.
// Without a speaker choice (`cabinet.shape` false) there is no distance, and
// only the first three microphones and places are offered.
import QtQuick
import Sonora

Item {
    id: front
    required property FaceBridge face
    required property var spec
    property var cabinet: null
    objectName: "faceCabFront"
    // Slice K2 draws it.
}
