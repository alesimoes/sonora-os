// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hardware-style faceplate of the insert the panel shows, when it has
// one (InsertModel.panelFaceplate, plugin_faceplate.h; one of the three drawn
// ones, or a rack laid out from a table, FaceplateRack): the panel drawn at
// its design size, 900 wide, and scaled as one piece to the width it is
// given, so its proportions are the unit's at any panel width. A plug-in
// without a faceplate loads nothing and takes no room: the generic panel
// stands alone, as before.
import QtQuick
import Sonora

Item {
    id: view
    property InsertModel inserts: null
    // "lume", "talon", "aurea", "tape", "echo", "dehum", "stereolock", "mastering2", "rack" or "" (none).
    property string kind: ""
    // The window's shell, so a value typed on a knob keeps the keys to itself.
    property var shell: null
    property bool wheelEnabled: true
    readonly property bool present: plate.item !== null
    // The parameter keys the faceplate carries; the generic panel lists the rest.
    readonly property var covered: present ? plate.item.covered : []
    readonly property real drawScale: width / 900

    objectName: "faceplateView"
    height: present ? Math.round(plate.item.height * drawScale) : 0

    FaceBridge {
        id: bridge
        inserts: view.inserts
        drawScale: Math.max(0.1, view.drawScale)
        wheelEnabled: view.wheelEnabled
        shell: view.shell
    }
    readonly property bool powered: info.active !== false
    function togglePower() { inserts.setActive(inserts.panelTrack, inserts.panelSlot, !powered) }

    readonly property var info: inserts !== null ? inserts.panelSlotInfo : ({})
    function toggleBypass() { inserts.toggleBypass(inserts.panelTrack, inserts.panelSlot) }

    Loader {
        id: plate
        transformOrigin: Item.TopLeft
        scale: view.drawScale
        sourceComponent: view.kind === "lume" ? lume : view.kind === "talon" ? talon
                         : view.kind === "aurea" ? aurea : view.kind === "tape" ? tape
                         : view.kind === "echo" ? echo : view.kind === "dehum" ? dehum
                         : view.kind === "stereolock" ? stereolock
                         : view.kind === "mastering2" ? mastering2
                         : view.kind === "rack" ? rack : null
    }
    Component {
        id: lume
        FaceplateLume { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: talon
        FaceplateTalon { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: aurea
        FaceplateAurea {
            face: bridge
            bypassed: view.info.bypass === true
            onBypassClicked: view.toggleBypass()
            powered: view.powered
            onPowerClicked: view.togglePower()
        }
    }
    Component {
        id: tape
        FaceplateTape { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: echo
        FaceplateEcho { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: dehum
        FaceplateDehum { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: stereolock
        FaceplateStereoLock { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: mastering2
        FaceplateMastering2 { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: rack
        FaceplateRack {
            face: bridge
            spec: view.inserts !== null ? view.inserts.panelFaceSpec : ({})
            bypassed: view.info.bypass === true
            onBypassClicked: view.toggleBypass()
        }
    }
}
