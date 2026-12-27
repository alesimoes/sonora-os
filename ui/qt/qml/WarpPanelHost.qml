// SPDX-License-Identifier: GPL-3.0-or-later
//
// Holds the Warp panel (ui/elastic), whose QML comes as text from that module
// and is made the first time clip.warp asks for it.
import QtQuick

Item {
    id: host
    property var shell: null
    property var session: null
    property Item panel: null
    anchors.fill: parent
    z: 9

    function show() {
        const warp = session.warp()
        if (panel === null) {
            panel = Qt.createQmlObject(warp.panelQml, host, "qrc:/sonora/qml/WarpPanel.qml")
            panel.shell = Qt.binding(() => host.shell)
            panel.controller = warp
        }
        panel.show()
    }
}
