// SPDX-License-Identifier: GPL-3.0-or-later
//
// One insert or send cell in an Edit track header band: the plug-in or bus
// name when the slot is in use, else its letter. It only reads; a click asks
// for the Mix window, where the slot is edited, so no click here does nothing.
import QtQuick
import Sonora

Rectangle {
    id: cell
    property var info: ({ present: false })
    property string label: ""
    signal clicked()
    // A function: whether a right-click opens a menu here now. Where it does
    // not, the click goes on to the header under the cell.
    property var offersMenu: null
    signal menuRequested(real x, real y)

    height: 14
    radius: Theme.radiusSmall
    color: !info.present ? Theme.sunken
           : info.faulted ? Theme.alarmSurface
           : info.bypass ? Theme.bypass
           : info.active === false || info.mute ? Theme.panel
           : Theme.raised
    border.width: 1
    border.color: Theme.borderSubtle

    Text {
        anchors { fill: parent; leftMargin: 2; rightMargin: 2 }
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: cell.info.present ? Text.AlignLeft : Text.AlignHCenter
        elide: Text.ElideMiddle
        text: cell.label
        color: cell.info.present ? Theme.text : Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline
               weight: cell.info.present ? Font.DemiBold : Font.Normal }
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: (m) => {
            if (m.button === Qt.RightButton && !(cell.offersMenu !== null && cell.offersMenu()))
                m.accepted = false
        }
        onClicked: (m) => m.button === Qt.RightButton ? cell.menuRequested(m.x, m.y) : cell.clicked()
    }
    Hint { text: cell.info.present ? "Open in Mix" : "Empty: choose in Mix" }
}
