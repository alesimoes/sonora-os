// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loading card over the application while a session comes up
// (loading_model.h). It sits under every dialog and takes no focus, so a
// recovery question or a notice is answered over it; the operator can also
// put it away.
import QtQuick
import Sonora

Item {
    id: overlay
    // LoadingModel, or null where it is not wired.
    property var loading: null
    objectName: "loadingOverlay"
    visible: loading !== null && loading.busy

    Rectangle {
        anchors.fill: parent
        color: Theme.window
        opacity: 0.8
    }
    // A click must not edit what is still being loaded.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: (wheel) => wheel.accepted = true
    }
    LoadingCard {
        anchors.centerIn: parent
        width: Math.min(560, overlay.width - 2 * Theme.space6)
        productName: overlay.loading !== null ? overlay.loading.productName : ""
        version: overlay.loading !== null ? overlay.loading.version : ""
        stage: overlay.loading !== null ? overlay.loading.stage : ""
        progress: overlay.loading !== null ? overlay.loading.progress : 0

        SButton {
            objectName: "loadingDismiss"
            text: "Continue without waiting"
            onClicked: overlay.loading.dismiss()
        }
    }
}
