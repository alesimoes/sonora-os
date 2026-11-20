// SPDX-License-Identifier: GPL-3.0-or-later
//
// Middle-button drag over an area, as incremental scene-pixel deltas
// (ADR-0300): the hand moves, the content follows. Put it over the area as a
// sibling, never inside a Flickable's content (that moves with the scroll and
// corrupts the delta); it is measured in scene coordinates from where the
// press began, and takes the button from any control under the pointer. A
// middle click without a drag does nothing.
import QtQuick

Item {
    id: pan
    signal moved(real dx, real dy)

    DragHandler {
        acceptedButtons: Qt.MiddleButton
        target: null
        grabPermissions: PointerHandler.CanTakeOverFromAnything
        cursorShape: Qt.ClosedHandCursor
        property real lastX: 0
        property real lastY: 0
        onActiveChanged: {
            if (!active) return
            lastX = centroid.scenePressPosition.x
            lastY = centroid.scenePressPosition.y
        }
        onTranslationChanged: {
            if (!active) return
            const x = centroid.scenePosition.x
            const y = centroid.scenePosition.y
            pan.moved(x - lastX, y - lastY)
            lastX = x
            lastY = y
        }
    }
}
