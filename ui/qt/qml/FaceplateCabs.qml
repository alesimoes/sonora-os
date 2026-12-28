// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Cab while CABINET stands at a cabinet (ADR-0417 section 7), 900 x 560
// (docs/design/classic-heads/cabinets.md): the front with its speakers and the
// microphone (FaceCabFront), what the speaker is (FaceCabPlate), the response
// being heard (FaceCabCurve), and the choices in words beside them. The
// drawing is one way to move the parameters, never the only one.
import QtQuick
import Sonora

Item {
    id: cab
    required property FaceBridge face
    // panelFaceSpec: covered, cabinets (cabinet_catalog_map.h).
    required property var spec
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: spec.covered
    readonly property int designWidth: 900
    readonly property int designHeight: 560
    // The chosen cabinet's row; null past the catalogue.
    readonly property var cabinet: {
        const n = face.now("cabinet").step
        return n >= 1 && n <= spec.cabinets.list.length ? spec.cabinets.list[n - 1] : null
    }
    // The speaker in it: the choice, or the cabinet's own at MATCHED. Null for
    // a cabinet that has none to name.
    readonly property var speaker: {
        if (cabinet === null || !cabinet.shape) return null
        const n = face.now("speaker").step
        return spec.cabinets.speakers[(n >= 1 ? n : cabinet.matched) - 1]
    }

    objectName: "faceplate_cabs"
    width: designWidth
    height: designHeight

    FaceCabFront { face: cab.face; spec: cab.spec; cabinet: cab.cabinet }
    FaceCabPlate { speaker: cab.speaker }
    FaceCabCurve { face: cab.face }
}
