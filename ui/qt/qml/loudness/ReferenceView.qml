// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Loudness' Reference view (ADR-0419): the references on the left; the two
// curves, their difference and who occupies each frequency on the right. It draws what BalanceModel says
// and computes nothing. Being on screen is the engine's analysis being on.
import QtQuick
import Sonora
import ".."

Item {
    id: view
    required property QtObject refs

    Component.onCompleted: refs.active = true
    Component.onDestruction: if (refs !== null) refs.active = false

    DropArea {
        anchors.fill: parent
        onDropped: (d) => {
            if (!d.hasUrls) return
            for (let i = 0; i < d.urls.length; ++i) view.refs.add(d.urls[i].toString())
        }
    }

    ReferenceList {
        id: list
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
        width: 190
        refs: view.refs
    }

    Item {
        id: right
        anchors { left: list.right; leftMargin: Theme.space3; right: parent.right; top: parent.top; bottom: parent.bottom }

        Row {
            id: tools
            spacing: Theme.space2
            SButton {
                objectName: "balanceReset"
                height: 24
                text: "Reset"
                onClicked: view.refs.reset()
            }
            SButton {
                objectName: "balanceLast10"
                height: 24
                text: "Last 10 s"
                active: view.refs.last10
                onClicked: view.refs.last10 = !view.refs.last10
            }
            Text {
                objectName: "balanceMatched"
                anchors.verticalCenter: parent.verticalCenter
                text: view.refs.matchedText
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }
        // A refusal is held until dismissed or the next success.
        Rectangle {
            id: notice
            objectName: "balanceNotice"
            readonly property string message: view.refs.notice
            anchors { left: parent.left; right: parent.right; top: tools.bottom; topMargin: visible ? Theme.space1 : 0 }
            visible: message.length > 0
            height: visible ? noticeText.implicitHeight + 8 : 0
            radius: Theme.radiusSmall
            color: Theme.alarmSurface
            border.color: Theme.alarm
            Text {
                id: noticeText
                anchors { left: parent.left; right: parent.right; margins: Theme.space2; verticalCenter: parent.verticalCenter }
                text: notice.message
                wrapMode: Text.Wrap
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            MouseArea { anchors.fill: parent; onClicked: view.refs.clearNotice() }
        }
        Text {
            id: stateLine
            objectName: "balanceState"
            anchors { left: parent.left; right: parent.right; top: notice.bottom; topMargin: visible ? Theme.space1 : 0 }
            visible: view.refs.stateText.length > 0
            height: visible ? implicitHeight : 0
            text: view.refs.stateText
            wrapMode: Text.Wrap
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Item {
            id: plots
            anchors { left: parent.left; right: parent.right; top: stateLine.bottom; bottom: parent.bottom
                      topMargin: Theme.space1 }
            CurvePlot {
                id: curves
                objectName: "balanceCurves"
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: Math.round(plots.height * (stack.visible ? 0.27 : 0.35))
                mix: view.refs.mixDb
                reference: view.refs.referenceDb
            }
            DifferencePlot {
                objectName: "balanceDifference"
                anchors { left: parent.left; right: parent.right; top: curves.bottom; bottom: stack.top
                          topMargin: Theme.space1; bottomMargin: stack.visible ? Theme.space1 : 0 }
                difference: view.refs.differenceDb
                regions: view.refs.regions
            }
            ShareStackPlot {
                id: stack
                objectName: "balanceShares"
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                visible: view.refs.shares.length > 0
                height: visible ? Math.round(plots.height * 0.34) : 0
                shares: view.refs.shares
            }
        }
    }
}
