// SPDX-License-Identifier: GPL-3.0-or-later
//
// True while any window, panel, dialog or menu is open over `scope`: the one
// answer the Edit and Mix windows read before they let the wheel move a
// fader, a pan, the strips or the timeline. An operator with a window open
// is working in that window, and a wheel turn must not change the mix under
// it. A child counts when it is visible (a loaded window, through its Loader)
// and is not one of `skip`, the window's own furniture, nor marks itself
// `notAnOverlay` (the resize borders, the lost-interface banners). A plain Item holds
// other things and counts through what it holds. It reads only properties,
// so the binding re-evaluates when any of them changes.
import QtQuick

QtObject {
    id: watch
    property Item scope: null
    // The children that are the window itself and never an overlay.
    property var skip: []
    // Children stacked below this z are the window's content.
    property real minZ: -1000000
    readonly property bool open: scope !== null && anyOpen(scope.children, true)

    function isLoader(c) { return c.sourceComponent !== undefined && c.status !== undefined }

    function counts(c) {
        if (c === null || c === undefined || c.visible !== true || c.notAnOverlay === true) return false
        if (isLoader(c)) return c.item !== null && counts(c.item)
        // Not drawn itself: a holder, counted by what it holds.
        if (c.color === undefined && c.acceptedButtons === undefined) return anyOpen(c.children, false)
        return c.width > 0 && c.height > 0
    }

    function anyOpen(kids, top) {
        for (let i = 0; i < kids.length; ++i) {
            const c = kids[i]
            if (top) {
                if (c.z === undefined || c.z < watch.minZ) continue
                if (watch.skip.indexOf(c) >= 0) continue
            }
            if (counts(c)) return true
        }
        return false
    }
}
