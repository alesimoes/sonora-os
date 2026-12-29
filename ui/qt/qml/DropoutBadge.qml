// SPDX-License-Identifier: GPL-3.0-or-later
//
// The xrun and disk-overrun count, hidden at zero and red above it. A dropout
// in a take is the thing an engineer must not find out about afterwards, so
// the badge sits in the bar and in the folded strip, never in a menu.
import QtQuick
import Sonora

Item {
    id: badge
    required property ShellModel shell
    property bool small: false
    readonly property int count: shell.engineAlive ? shell.xruns + shell.overruns : 0
    // Forced by a test; the real source is the mouse.
    property bool hot: hover.hovered
    // Says what happened and over what span: the bare triangle beside the take
    // number reads as "this take has a problem", which the count does not mean.
    readonly property string detail: "Audio dropouts: " + shell.xruns + (shell.xruns === 1 ? " xrun, " : " xruns, ")
        + shell.overruns + (shell.overruns === 1 ? " disk overrun.\n" : " disk overruns.\n")
        + "The sound device or the disk fell behind; audio recorded or played at that moment has a gap. "
        + "Xruns count since the audio device opened, not per take."

    visible: count > 0
    implicitWidth: row.implicitWidth
    implicitHeight: small ? Theme.barCollapsedHeight : 24
    width: implicitWidth
    height: implicitHeight
    Accessible.role: Accessible.StaticText
    Accessible.name: detail

    Row {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Item {
            width: badge.small ? 12 : 16; height: width
            anchors.verticalCenter: parent.verticalCenter
            Icon { anchors.fill: parent; name: "xrun"; color: Theme.record }
        }
        Text {
            objectName: "xrunCount"
            anchors.verticalCenter: parent.verticalCenter
            text: badge.count
            color: Theme.record
            font {
                family: Theme.fontFamily; pixelSize: badge.small ? Theme.textCaption : Theme.textSmall
                weight: Font.Bold; features: { "tnum": 1 }
            }
        }
    }
    HoverHandler { id: hover }
    Tip { objectName: "dropoutTip"; text: badge.detail; shown: badge.hot }
}
