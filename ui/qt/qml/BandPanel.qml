// SPDX-License-Identifier: GPL-3.0-or-later
//
// The parameter area of a banded plug-in's insert (docs/design/
// multiband-faceplate.md, ADR-0308), which InsertPanel loads when the plug-in
// declares a band layout: the crossover strip on top, one column per active
// band under it (equal widths, 144 to 220 dp; narrower than that they scroll
// sideways and the strip stays), then the parameters no band owns in a
// generic section. Inactive bands are not drawn, not dimmed: a delegate
// exists only for each active band.
//
// The Repeaters take a count, never the model's lists: those are rebuilt
// with every value that moves, and a rebuilt delegate would drop the knob
// under the user's hand.
import QtQuick
import Sonora

Column {
    id: panel
    required property var inserts
    // Where a drop-down of the global section draws its list.
    property Item popupParent: null
    readonly property var bands: inserts.panelBands
    readonly property int count: bands.active === true ? bands.columns.length : 0
    readonly property bool anySolo: bands.active === true && bands.columns.some(c => c.solo.on === true)
    property int hovered: -1
    readonly property real gap: Theme.space2
    readonly property real columnWidth: count === 0 ? Theme.bandColumnMin
        : Math.max(Theme.bandColumnMin, Math.min(Theme.bandColumnMax, (width - gap * (count - 1)) / count))
    readonly property real needs: count * columnWidth + gap * Math.max(0, count - 1)
    readonly property bool scrolls: needs > width + 0.5
    readonly property var emptyColumn: ({ slot: 0, name: "", span: "", solo: {}, bypass: {}, knobs: [], grId: "" })

    objectName: "bandPanel"
    spacing: Theme.space2

    function columnAt(i) { const c = (bands.columns ?? [])[i]; return c !== undefined ? c : emptyColumn }

    BandStrip {
        inserts: panel.inserts
        width: panel.width
        hovered: panel.hovered
    }

    Item {
        width: panel.width
        height: columns.height + (panel.scrolls ? 10 : 0)
        Flickable {
            id: flick
            objectName: "bandColumns"
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: columns.height
            contentWidth: Math.max(panel.width, panel.needs)
            contentHeight: columns.height
            clip: true
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            Row {
                id: columns
                x: Math.max(0, (flick.width - width) / 2)
                spacing: panel.gap
                Repeater {
                    model: panel.count
                    BandColumn {
                        required property int index
                        inserts: panel.inserts
                        bandIndex: index
                        column: panel.columnAt(index)
                        anySolo: panel.anySolo
                        columnWidth: panel.columnWidth
                        onHotChanged: {
                            if (hot) panel.hovered = index
                            else if (panel.hovered === index) panel.hovered = -1
                        }
                    }
                }
            }
            // The wheel scrolls sideways when the columns do not fit.
            WheelHandler {
                enabled: panel.scrolls
                orientation: Qt.Vertical
                onWheel: (e) => flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width,
                                                                       flick.contentX - e.angleDelta.y))
            }
        }
        Rectangle {
            objectName: "bandScrollBar"
            visible: panel.scrolls
            anchors.bottom: parent.bottom
            x: flick.contentWidth > 0 ? flick.contentX / flick.contentWidth * flick.width : 0
            width: flick.contentWidth > 0 ? flick.width * flick.width / flick.contentWidth : 0
            height: 6
            radius: 3
            color: Theme.borderStrong
        }
    }

    Repeater {
        model: panel.inserts.panelBandGlobals
        InsertParamSection {
            inserts: panel.inserts
            popupParent: panel.popupParent
            width: panel.width
        }
    }
}
