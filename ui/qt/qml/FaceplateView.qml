// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hardware-style faceplate of the insert the panel shows, when it has
// one (InsertModel.panelFaceplate, plugin_faceplate.h; one of the three drawn
// ones, or a rack laid out from a table, FaceplateRack): the panel drawn at
// its design size, 900 wide, and scaled as one piece to the width it is
// given, so its proportions are the unit's at any panel width. A faceplate
// that names its own design size (`designWidth`, `designHeight`) is scaled to
// fit both that and `maxHeight`, never above 1, and centred. A plug-in
// without a faceplate loads nothing and takes no room: the generic panel
// stands alone, as before.
import QtQuick
import Sonora

Item {
    id: view
    property InsertModel inserts: null
    // "lume", "talon", "aurea", "tape", "echo", "dehum", "stereolock", "mastering2", "consoleeq", "channel", "drumtrigger", "rack" or "" (none).
    property string kind: ""
    // The window's shell, so a value typed on a knob keeps the keys to itself.
    property var shell: null
    property bool wheelEnabled: true
    // AS Drum Trigger's "Make a kit...": whether the shell has the window.
    property bool drumKitAvailable: false
    signal drumKitRequested()
    readonly property bool present: plate.item !== null
    // The parameter keys the faceplate carries; the generic panel lists the rest.
    readonly property var covered: present ? plate.item.covered : []
    // The height the faceplate may take; 0: any (the 900 wide rack units).
    property real maxHeight: 0
    readonly property bool sized: plate.item !== null && plate.item.designWidth !== undefined
    readonly property real drawScale: !sized ? width / 900
        : Math.min(1, width / plate.item.designWidth,
                   maxHeight > 0 ? maxHeight / plate.item.designHeight : 1)

    // The rack's own panel of a head or a cabinet, while its choice stands there (ADR-0417).
    // With AS Amp's HEAD off every voice has the heads' panel: it has the cabinet.
    readonly property string variant: rackSpec.variant !== undefined && rackSpec.variant !== ""
        && (bridge.now(rackSpec.variantKey).step >= rackSpec.variantFrom
            || (rackSpec.variant === "heads" && bridge.now("head_on").step === 0)) ? rackSpec.variant : ""

    // The band picked on the response graph, for a unit with a band strip, and
    // the pick made on the strip.
    property int selectedBand: 0
    signal bandPicked(int number)
    readonly property var rackSpec: inserts !== null && kind === "rack" ? inserts.panelFaceSpec : ({})
    readonly property bool stripped: present && rackSpec.detail !== undefined && rackSpec.detail.length > 0
    readonly property real stripTop: present ? plate.item.height + 3 : 0

    objectName: "faceplateView"
    height: !present ? 0 : Math.round((strip.item !== null ? stripTop + strip.item.height : plate.item.height) * drawScale)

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
        x: view.sized ? Math.max(0, Math.round((view.width - item.designWidth * view.drawScale) / 2)) : 0
        sourceComponent: view.kind === "lume" ? lume : view.kind === "talon" ? talon
                         : view.kind === "aurea" ? aurea : view.kind === "tape" ? tape
                         : view.kind === "echo" ? echo : view.kind === "dehum" ? dehum
                         : view.kind === "stereolock" ? stereolock
                         : view.kind === "mastering2" ? mastering2
                         : view.kind === "channel" ? channel
                         : view.kind === "consoleeq" ? consoleeq
                         : view.kind === "drumtrigger" ? drumtrigger
                         : view.variant === "heads" ? heads : view.variant === "cabs" ? cabs
                         : view.kind === "rack" ? rack : null
    }
    // The rack's second unit, right under it.
    Loader {
        id: strip
        active: view.stripped
        y: view.stripTop * view.drawScale
        transformOrigin: Item.TopLeft
        scale: view.drawScale
        sourceComponent: FaceBandStrip {
            face: bridge
            spec: view.rackSpec
            selectedBand: view.selectedBand
            onBandPicked: (n) => view.bandPicked(n)
        }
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
        id: channel
        FaceplateChannel { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: consoleeq
        FaceplateConsoleEq { face: bridge; bypassed: view.info.bypass === true; onBypassClicked: view.toggleBypass() }
    }
    Component {
        id: drumtrigger
        FaceplateDrumTrigger {
            face: bridge
            bypassed: view.info.bypass === true
            onBypassClicked: view.toggleBypass()
            kitMakerAvailable: view.drumKitAvailable
            onKitMakerClicked: view.drumKitRequested()
        }
    }
    Component {
        id: heads
        FaceplateHeads {
            face: bridge
            spec: view.rackSpec
            bypassed: view.info.bypass === true
            onBypassClicked: view.toggleBypass()
        }
    }
    Component {
        id: cabs
        FaceplateCabs {
            face: bridge
            spec: view.rackSpec
            bypassed: view.info.bypass === true
            onBypassClicked: view.toggleBypass()
        }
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
