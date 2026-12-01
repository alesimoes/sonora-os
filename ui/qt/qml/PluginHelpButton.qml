// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "?" in the title row of the insert panel and the help it opens: what the
// plug-in is, how to use it, every control and its circuit, from the files
// compiled in (PluginHelpModel). It shows only when the page of the plug-in
// is whole; the modal covers the whole window, not just the panel.
import QtQuick
import Sonora

SButton {
    id: button
    // The processor's directory under plugins/native, from InsertModel.panelNative.
    property string plugin
    property var shell: null
    function close() { dialog.close() }

    objectName: "insertPanelHelp"
    visible: pluginHelp.available
    text: "?"
    tip: "Help: what this plug-in does, how to use it, every control and its circuit"
    implicitHeight: 22
    onClicked: dialog.show()

    PluginHelp {
        id: pluginHelp
        plugin: button.plugin
    }
    PluginHelpDialog {
        id: dialog
        parent: button.Window.contentItem
        anchors.fill: parent
        help: pluginHelp
        shell: button.shell
    }
}
