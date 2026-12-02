// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window's Advanced row: the four numbers behind the preset
// (tolerance, strength, scan, max offset); editing one makes the preset read
// Custom. Draws what SyncTracksController says. Out of SyncTracksWindow.qml,
// which is long enough.
import QtQuick
import Sonora

Row {
    id: row
    required property var st
    required property bool running
    objectName: "stAdvancedRow"
    visible: false
    spacing: Theme.space2
    height: visible ? 30 : 0
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "Tolerance"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stTolDown"
        text: "\u2212"
        available: !row.running && row.st.toleranceMs > 0
        onClicked: if (available) row.st.setToleranceMs(row.st.toleranceMs - 0.5)
    }
    Text {
        objectName: "stTolValue"
        anchors.verticalCenter: parent.verticalCenter
        width: 56
        horizontalAlignment: Text.AlignHCenter
        text: row.st.toleranceMs.toFixed(1) + " ms"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stTolUp"
        text: "+"
        available: !row.running && row.st.toleranceMs < 30
        onClicked: if (available) row.st.setToleranceMs(row.st.toleranceMs + 0.5)
    }
    Item { width: Theme.space3; height: 1 }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "Strength"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stStrDown"
        text: "\u2212"
        available: !row.running && row.st.strengthPercent > 0
        onClicked: if (available) row.st.setStrengthPercent(row.st.strengthPercent - 5)
    }
    Text {
        objectName: "stStrValue"
        anchors.verticalCenter: parent.verticalCenter
        width: 48
        horizontalAlignment: Text.AlignHCenter
        text: row.st.strengthPercent + " %"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stStrUp"
        text: "+"
        available: !row.running && row.st.strengthPercent < 100
        onClicked: if (available) row.st.setStrengthPercent(row.st.strengthPercent + 5)
    }
    Item { width: Theme.space3; height: 1 }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "Scan"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stScanDown"
        text: "\u2212"
        available: !row.running && row.st.scanMs > 20
        onClicked: if (available) row.st.setScanMs(Math.max(20, row.st.scanMs - 5))
    }
    Text {
        objectName: "stScanValue"
        anchors.verticalCenter: parent.verticalCenter
        width: 56
        horizontalAlignment: Text.AlignHCenter
        text: row.st.scanMs + " ms"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stScanUp"
        text: "+"
        available: !row.running && row.st.scanMs < 150
        onClicked: if (available) row.st.setScanMs(Math.min(150, row.st.scanMs + 5))
    }
    Item { width: Theme.space3; height: 1 }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "Max offset"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stMaxLagDown"
        text: "\u2212"
        available: !row.running && row.st.maxLagMs > 20
        onClicked: if (available) row.st.setMaxLagMs(Math.max(20, row.st.maxLagMs - 10))
    }
    Text {
        objectName: "stMaxLagValue"
        anchors.verticalCenter: parent.verticalCenter
        width: 56
        horizontalAlignment: Text.AlignHCenter
        text: row.st.maxLagMs + " ms"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stMaxLagUp"
        text: "+"
        available: !row.running && row.st.maxLagMs < 120
        onClicked: if (available) row.st.setMaxLagMs(Math.min(120, row.st.maxLagMs + 10))
    }
}
