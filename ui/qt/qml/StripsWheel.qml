// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wheel over the Mix window's strips (out of MixWindow.qml).
// The wheel moves the strips sideways as a mixer's does, Shift too;
// Ctrl (or a plain wheel when only the height overflows) moves them
// up and down. A touchpad's pixel deltas are used as they come.
// Where the pointer is over a control that takes the wheel itself, the
// strips do not move. `flick` is the strips' Flickable, with its scrollBy.
import QtQuick
import Sonora

WheelHandler {
    required property Flickable flick
    // True where the pointer is over something that takes the wheel
    // itself (a fader, a pan, a button, a field): the wheel then changes
    // that control and never moves the strips.
    function overControl(p) {
        let it = flick.contentItem
        let x = p.x, y = p.y
        for (let n = 0; n < 32; ++n) {
            const c = it.childAt(x, y)
            if (c === null) return false
            if (c.acceptedButtons !== undefined || c.cursorPosition !== undefined) return true
            const q = it.mapToItem(c, x, y)
            it = c; x = q.x; y = q.y
        }
        return false
    }
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
    onWheel: (e) => {
        if (overControl(Qt.point(e.x, e.y))) return
        const px = e.pixelDelta
        const hasPx = px.x !== 0 || px.y !== 0
        let dx = hasPx ? -px.x : -e.angleDelta.x
        let dy = hasPx ? -px.y : -e.angleDelta.y
        const wide = flick.contentWidth > flick.width + 0.5
        const tall = flick.contentHeight > flick.height + 0.5
        if (dx === 0 && dy !== 0) {
            const vertical = (e.modifiers & Qt.ControlModifier) !== 0 || (tall && !wide)
            if (!vertical) { dx = dy; dy = 0 }
        }
        flick.scrollBy(dx, dy)
    }
}
