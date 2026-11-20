// SPDX-License-Identifier: GPL-3.0-or-later
//
// A few short choices side by side, one lit (ADR-0304). The row is as wide as
// it is given; each segment takes a share of it by the length of its label, so
// a long label and a short one both fit. InsertModel chooses this style only
// when the labels are few and short (panel_layout.h): never a wrapped grid.
import QtQuick
import Sonora

Item {
    id: seg
    property string key
    property var labels: []
    property int current: -1
    signal picked(int index)
    signal reset()

    implicitHeight: 24
    readonly property int gap: 2
    readonly property real weightSum: {
        let sum = 0
        for (let i = 0; i < labels.length; ++i) sum += labels[i].length + 3
        return Math.max(1, sum)
    }

    Row {
        spacing: seg.gap
        Repeater {
            model: seg.labels
            SButton {
                required property int index
                required property string modelData
                objectName: "choice_" + seg.key + "_" + index
                text: modelData
                height: seg.implicitHeight
                width: (seg.width - seg.gap * (seg.labels.length - 1)) * (modelData.length + 3) / seg.weightSum
                fontPx: Theme.textCaption
                active: seg.current === index
                onClicked: (m) => {
                    if (m.modifiers & Qt.AltModifier) seg.reset()
                    else seg.picked(index)
                }
            }
        }
    }
}
