// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Zoomer (Z) and Scrubber (S) buttons of the Edit window's tool row
// (ADR-0158, ADR-0219). They only switch the tool through the command the
// keys use, so a button and F5/F9 cannot disagree.
import QtQuick
import Sonora

Row {
    id: root
    required property var edit
    spacing: 2
    Repeater {
        model: [["Z", "Zoomer", "tool.zoom"], ["S", "Scrubber", "tool.scrub"]]
        SButton {
            required property var modelData
            text: modelData[0]
            implicitWidth: 26
            active: root.edit.session.tool === modelData[1]
            onClicked: root.edit.shell.invoke(modelData[2], -1)
        }
    }
}
