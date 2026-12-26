// SPDX-License-Identifier: GPL-3.0-or-later
//
// Everything the window says that is not a control: no full-width bar.
// Info is a toast that leaves after 4 s; a warning or an error is a toast
// that stays until its x; the bell counts what is held and opens the list;
// a standing condition (engine offline, no inputs, no GPU) is a chip in the
// toolbar. The held notices still belong to their models; the feed only
// presents them (NotificationFeed), and a Dismiss here asks the owner.
//
// Over the whole window, drawing only in the corners: it takes no click
// outside its toasts, the chip, the bell and the open popover.
import QtQuick
import Sonora

Item {
    id: layer
    required property ShellModel shell
    required property SessionModel session
    // The bar the chip and the bell sit at the right end of.
    required property Item toolbar
    // Where the toasts stand on: the top of the footer.
    property real bottomEdge: height
    readonly property real indicatorsWidth: indicators.width
    // The missing-audio model (ADR-0301); the app sets it, a test that loads
    // this file without it has no such entries.
    readonly property QtObject missing: typeof missingMedia !== "undefined" ? missingMedia : null

    NotificationFeed {
        id: feed
        // The corner holds three toasts; the ones drawn with their own
        // controls (render, consolidate, refusals) take their places first.
        toastLimit: Math.max(0, 3 - layer.ownToastCount)
        onDismissRequested: (key, index) => layer.dismissHeld(key, index)
    }
    Timer {
        interval: 250
        running: true
        repeat: true
        onTriggered: feed.tick()
    }

    function dismissHeld(key, index) {
        if (key === "notices") shell.dismissNotice(index)
        else if (key === "repairs") session.dismissRepair(index)
        else if (key === "trackRefusal") session.dismissTrackRefusal()
        else if (key === "routingRefusal") session.dismissRoutingRefusal()
        else if (key === "consolidate" && !shell.consolidateRunning) shell.dismissConsolidate()
        else if (key === "render" && !shell.renderRunning) shell.dismissRender()
        // Dismissing a missing-file warning is Skip: its silence stays listed.
        else if (key === "missing-media" && missing) missing.skipText(missing.notices[index])
    }
    function repairText(r) {
        return "Repaired to open: " + r.path + "  " + r.was + " → " + r.now + "  (" + r.why + ")"
    }
    function one(t) { return t.length > 0 ? [t] : [] }
    // Each held source, mirrored so the popover lists it and the bell counts it.
    function syncNotices() { feed.setSource("notices", shell.notices, NotificationFeed.Warning) }
    function syncRepairs() {
        feed.setSource("repairs", session.repairs.map(repairText), NotificationFeed.Warning, true)
    }
    function syncTrackRefusal() {
        feed.setSource("trackRefusal", one(session.trackRefusal), NotificationFeed.Warning, true)
    }
    function syncRoutingRefusal() {
        feed.setSource("routingRefusal", one(session.routingRefusal), NotificationFeed.Warning, true)
    }
    function syncConsolidate() {
        feed.setSource("consolidate", one(shell.consolidateRunning ? "" : shell.consolidateText),
                       shell.consolidateFailed ? NotificationFeed.Warning : NotificationFeed.Info, true)
    }
    function syncRender() {
        feed.setSource("render", one(shell.renderRunning ? "" : shell.renderNotice),
                       NotificationFeed.Warning, true)
    }
    // Held while the file is missing: skipped ones stay listed, dimmed, with
    // no toast of their own and no part in the bell's count.
    function syncMissing() {
        if (!missing) return
        feed.setSource("missing-media", missing.notices, NotificationFeed.Warning)
        feed.setSource("missing-media-skipped", missing.skippedNotices, NotificationFeed.Info, true)
    }
    Component.onCompleted: {
        syncNotices(); syncRepairs(); syncTrackRefusal(); syncRoutingRefusal()
        syncConsolidate(); syncRender(); syncMissing()
    }
    Connections {
        target: layer.missing
        ignoreUnknownSignals: true
        function onChanged() { layer.syncMissing() }
    }
    Connections {
        target: layer.shell
        function onNoticesChanged() { layer.syncNotices() }
        function onConsolidateChanged() { layer.syncConsolidate() }
        function onRenderChanged() { layer.syncRender() }
        // The status line was a 2.5 s strip at the bottom; now an info toast.
        function onSaid(message) { feed.post(message, NotificationFeed.Info) }
    }
    Connections {
        target: layer.session
        function onRepairsChanged() { layer.syncRepairs() }
        function onTrackRefusalChanged() { layer.syncTrackRefusal() }
        function onRoutingRefusalChanged() { layer.syncRoutingRefusal() }
        // Per-session state: what the last session said is not this one's.
        function onSessionOpened() { feed.reset() }
    }

    // --- the toolbar's right end ---
    NotificationIndicators {
        id: indicators
        objectName: "notificationIndicators"
        x: layer.toolbar.x + layer.toolbar.width - width - Theme.space4
        y: layer.toolbar.y + (layer.toolbar.height - height) / 2
        height: layer.toolbar.height
        shell: layer.shell
        feed: feed
        centerOpen: notificationCenter.visible
        onBellClicked: notificationCenter.visible = !notificationCenter.visible
    }
    MouseArea {
        anchors.fill: parent
        visible: notificationCenter.visible
        onClicked: notificationCenter.visible = false
    }
    NotificationCenter {
        id: notificationCenter
        objectName: "notificationCenter"
        visible: false
        x: layer.width - width - Theme.space4
        y: layer.toolbar.y + layer.toolbar.height + Theme.space1
        feed: feed
        onLocateRequested: (text) => { if (layer.missing) layer.missing.locateText(text) }
        onSkipRequested: (text) => { if (layer.missing) layer.missing.skipText(text) }
    }
    Loader {
        id: missingHost
        // Read here, not inside the component: in the dialog's own scope
        // `layer` is the Item's layer group (QQuickItemLayer), which has no
        // `missing`, so `model: layer.missing` assigned undefined.
        readonly property QtObject dialogModel: layer.missing
        anchors.fill: parent
        active: dialogModel !== null
        sourceComponent: MissingMediaDialog { model: missingHost.dialogModel }
    }
    Loader {
        id: missingModelsHost
        // A capture or a response the session names and does not hold
        // (MissingModelsDialog.qml). The same scope rule as above.
        readonly property QtObject dialogModel: typeof missingModels !== "undefined" ? missingModels : null
        anchors.fill: parent
        active: dialogModel !== null && dialogModel.open
        sourceComponent: MissingModelsDialog { model: missingModelsHost.dialogModel }
    }

    // --- the toast stack: bottom right, the newest lowest ---
    // Anchored one on the next rather than in a Column: a toast that appears
    // is where it is drawn at once, without waiting for a relayout, so a
    // click on its x lands on it.
    readonly property int ownToastCount: repairsRepeater.count
        + (trackRefusalToast.visible ? 1 : 0) + (routingRefusalToast.visible ? 1 : 0)
        + (consolidateToast.visible ? 1 : 0) + (renderToast.visible ? 1 : 0)
    // A floating window the toasts stand beside, not over: its buttons sit at
    // its foot, where the stack grows.
    property Item keepClear: null
    readonly property real toastRight: {
        const right = width - Theme.space4
        if (!keepClear || keepClear.x >= right || keepClear.x + keepClear.width <= right - 360) return right
        return Math.max(360 + Theme.space4, keepClear.x - Theme.space3)
    }

    Item {
        id: floor
        x: layer.toastRight - 360
        y: layer.bottomEdge - Theme.space4
        width: 360
        height: 0
    }
    // An output change refused (ADR-0024), kept until dismissed or until a
    // routing change goes through.
    NotificationToast {
        id: routingRefusalToast
        objectName: "routingRefusal"
        actionName: "dismissRoutingRefusal"
        anchors { right: floor.right; bottom: floor.top }
        visible: layer.session.routingRefusal.length > 0
        severity: NotificationFeed.Warning
        text: layer.session.routingRefusal
        onDismissed: layer.session.dismissRoutingRefusal()
    }
    // Render in place (ADR-0051): progress with a Cancel while it runs,
    // then how it ended, kept until dismissed or the next one.
    NotificationToast {
        id: renderToast
        objectName: "renderStatus"
        textName: "renderText"
        anchors { right: floor.right; bottom: routingRefusalToast.visible ? routingRefusalToast.top : routingRefusalToast.bottom; bottomMargin: routingRefusalToast.visible ? Theme.space2 : 0 }
        visible: layer.shell.renderRunning || layer.shell.renderNotice.length > 0
        actionName: layer.shell.renderRunning ? "cancelRender" : "dismissRender"
        actionText: layer.shell.renderRunning ? "Cancel" : ""
        severity: layer.shell.renderRunning ? NotificationFeed.Info : NotificationFeed.Warning
        text: layer.shell.renderRunning
              ? (layer.session.renderWhat.length > 0 ? layer.session.renderWhat : "Rendering")
                + "… " + Math.round(layer.shell.renderProgress * 100) + "%"
              : layer.shell.renderNotice
        onDismissed: layer.shell.dismissRender()
        onAction: layer.shell.cancelRender()
    }
    // Consolidate (ADR-0031 §6.1): the render's progress while it runs, and
    // a failure or refusal kept until dismissed.
    NotificationToast {
        id: consolidateToast
        objectName: "consolidateNotice"
        anchors { right: floor.right; bottom: renderToast.visible ? renderToast.top : renderToast.bottom; bottomMargin: renderToast.visible ? Theme.space2 : 0 }
        visible: layer.shell.consolidateText.length > 0
        actionName: layer.shell.consolidateRunning ? "cancelConsolidate" : "dismissConsolidate"
        actionText: layer.shell.consolidateRunning ? "Cancel" : ""
        severity: layer.shell.consolidateFailed ? NotificationFeed.Warning : NotificationFeed.Info
        text: layer.shell.consolidateText
        onDismissed: layer.shell.dismissConsolidate()
        onAction: layer.shell.invoke("session.consolidate_cancel", -1)
    }
    // A track command refused during a take (ADR-0023 §5), kept until
    // dismissed or until a track command goes through.
    NotificationToast {
        id: trackRefusalToast
        objectName: "trackRefusal"
        actionName: "dismissTrackRefusal"
        anchors { right: floor.right; bottom: consolidateToast.visible ? consolidateToast.top : consolidateToast.bottom; bottomMargin: consolidateToast.visible ? Theme.space2 : 0 }
        visible: layer.session.trackRefusal.length > 0
        severity: NotificationFeed.Warning
        text: layer.session.trackRefusal
        onDismissed: layer.session.dismissTrackRefusal()
    }
    // One per value the loader changed to open this session, kept until
    // dismissed: the old and the new value under its key path.
    Column {
        id: repairsColumn
        anchors { right: floor.right; bottom: trackRefusalToast.visible ? trackRefusalToast.top : trackRefusalToast.bottom; bottomMargin: trackRefusalToast.visible ? Theme.space2 : 0 }
        width: 360
        spacing: Theme.space2
        Repeater {
            id: repairsRepeater
            model: layer.session.repairs
            NotificationToast {
                required property var modelData
                required property int index
                objectName: "repairNotice"
                actionName: "dismissRepair"
                severity: NotificationFeed.Warning
                text: layer.repairText(modelData)
                onDismissed: layer.session.dismissRepair(index)
            }
        }
    }
    // What the feed holds without controls of its own: the notices, the
    // status line. Oldest at the top, the newest next to the held ones.
    Column {
        objectName: "toastStack"
        anchors {
            right: floor.right
            bottom: repairsRepeater.count > 0 ? repairsColumn.top : repairsColumn.bottom
            bottomMargin: repairsRepeater.count > 0 ? Theme.space2 : 0
        }
        width: 360
        spacing: Theme.space2
        Repeater {
            model: feed.toasts.slice().reverse()
            NotificationToast {
                required property var modelData
                objectName: "toast"
                actionName: "dismissToast"
                text: modelData.text
                severity: modelData.severity
                count: modelData.count
                onDismissed: feed.dismiss(modelData.id)
            }
        }
    }
}
