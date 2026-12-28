// SPDX-License-Identifier: GPL-3.0-or-later
//
// An input jack: drawing only. No hover, no tab stop, no parameter.
import QtQuick
import Sonora

Rectangle {
    width: 22
    height: 22
    radius: 11
    color: "#d6d4cf"
    border.color: "#55585b"
    Rectangle {
        anchors.centerIn: parent
        width: 14; height: 14; radius: 7
        color: "#77797c"
    }
    Rectangle {
        anchors.centerIn: parent
        width: 8; height: 8; radius: 4
        color: "#050505"
    }
}
