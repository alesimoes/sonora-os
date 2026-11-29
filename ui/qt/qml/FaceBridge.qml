// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a hardware-style faceplate needs of the insert it shows, in one
// place: where each parameter stands, how to move it, and the meters. The
// faceplate's controls take this and a parameter key; none of them talks to
// InsertModel on its own, and none keeps a value (what a control shows is
// what the model last accepted, as on the generic panel).
import QtQuick
import Sonora

QtObject {
    id: bridge
    property InsertModel inserts: null
    // The faceplate is drawn at `drawScale` of its design size; a tooltip is
    // drawn at 1/drawScale of that, so its words keep their size.
    property real drawScale: 1
    property bool wheelEnabled: true

    readonly property var values: inserts !== null ? inserts.panelValues : ({})
    readonly property var specs: {
        const out = {}
        const list = inserts !== null ? inserts.panelParams : []
        for (let i = 0; i < list.length; ++i) out[list[i].key] = list[i]
        return out
    }
    function has(key) { return specs[key] !== undefined }
    function now(key) { return values[key] !== undefined ? values[key] : ({ text: "", position: 0, step: -1 }) }
    function spec(key) { return specs[key] !== undefined ? specs[key] : ({ name: key, origin: 0, defaultPosition: 0, labels: [] }) }
    function hint(key) {
        const m = spec(key)
        const parts = [m.name + ": " + now(key).text]
        if (m.defaultText !== undefined && m.defaultText !== "") parts.push("Default " + m.defaultText)
        parts.push("Double-click or Alt-click: default. Wheel: adjust, Shift: fine")
        return parts.join("\n")
    }

    function begin() { inserts.paramBegin() }
    function move(key, position) { inserts.paramPosition(key, position) }
    function end() { inserts.paramEnd() }
    function reset(key) { inserts.paramReset(key) }
    function pick(key, step) { inserts.paramStep(key, step) }

    // The first meter of a kind ("gain_reduction", "input", "output"):
    // {valid, value}; no such meter, or no frame yet, is not valid.
    readonly property var meterValues: inserts !== null ? inserts.panelMeterValues : ({})
    function meter(kind) {
        const list = inserts !== null ? inserts.panelMeters : []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].kind !== kind) continue
            const v = meterValues[list[i].id]
            if (v !== undefined && v.valid === true) return v
        }
        return ({ valid: false, value: 0 })
    }
}
