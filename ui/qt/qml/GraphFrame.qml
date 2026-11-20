// SPDX-License-Identifier: GPL-3.0-or-later
//
// The frame every plug-in graph sits in: what it is (the title), what each
// axis is and in which unit (the line under the plot), and nothing at all
// while there is no data. An empty plot with a "waiting" label looks like a
// broken control and pushes the real controls off the panel; a graph with no
// data takes no room, and the panel says so once, in one line.
import QtQuick
import Sonora

Item {
    id: frame
    property string title
    property string xAxis
    property string yAxis
    property string note: ""
    property bool hasData: false
    default property alias content: holder.data

    visible: hasData
    height: visible ? column.implicitHeight : 0
    implicitWidth: holder.childrenRect.width

    Accessible.role: Accessible.Grouping
    Accessible.name: title + ", x: " + xAxis + ", y: " + yAxis

    Column {
        id: column
        width: parent.width
        spacing: 2
        Text {
            objectName: "graphTitle"
            width: parent.width
            elide: Text.ElideRight
            text: frame.title
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Item {
            id: holder
            width: parent.width
            height: childrenRect.height
        }
        Text {
            objectName: "graphAxes"
            width: parent.width
            wrapMode: Text.Wrap
            text: "x: " + frame.xAxis + "   y: " + frame.yAxis + (frame.note.length > 0 ? "   " + frame.note : "")
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }
}
