// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's view switches at its bottom left, beside the scroll bar
// (the top row is full at 1280 px): wider strips, and strips grouped by the
// bus they feed. It reads the window (`mix`) and owns no state of its own.
import QtQuick
import Sonora

Row {
    id: bar
    required property Item mix
    objectName: "mixViewBar"
    spacing: 2
    SButton {
        objectName: "wideStrips"
        text: "Wide"; implicitHeight: 16; fontPx: Theme.textCaption; bold: false
        active: bar.mix.wideStrips
        tip: "Wider strips: longer plug-in and track names"
        onClicked: bar.mix.wideStrips = !bar.mix.wideStrips
    }
    SButton {
        objectName: "groupByOutput"
        visible: bar.mix.sends !== null
        text: "By bus"; implicitHeight: 16; fontPx: Theme.textCaption; bold: false
        active: bar.mix.groupByOutput
        tip: "Stand each bus's tracks together, the bus right after them"
        onClicked: bar.mix.groupByOutput = !bar.mix.groupByOutput
    }
}
