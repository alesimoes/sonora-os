// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a hardware-style faceplate needs of the insert it shows, in one
// place: where each parameter stands, how to move it, and the meters. The
// faceplate's controls take this and a parameter key; none of them talks to
// InsertModel on its own, and none keeps a value (what a control shows is
// what the model last accepted, as on the generic panel).
import QtQuick
import Sonora
import "FaceHelp.js" as Words

QtObject {
    id: bridge
    property InsertModel inserts: null
    // The faceplate is drawn at `drawScale` of its design size; a tooltip is
    // drawn at 1/drawScale of that, so its words keep their size.
    property real drawScale: 1
    property bool wheelEnabled: true
    // The window's shell, so a typed value keeps the keys off the key map.
    property var shell: null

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
    // What the control does, in words; empty for a parameter nobody wrote one for.
    function help(key) { return Words.help(key, has("scale") ? "tuner" : "") }
    function hint(key) {
        const m = spec(key)
        const parts = [m.name + ": " + now(key).text]
        const what = help(key)
        if (what !== "") parts.push(what)
        if (m.defaultText !== undefined && m.defaultText !== "") parts.push("Default " + m.defaultText)
        parts.push("Double-click: type a value. Alt-click: default. Wheel: adjust, Shift: fine")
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
    // An output level on a VU printed for a line level of `dbu`: the dial's
    // 0 is that level, taking 0 dBu as -18 dBFS (the alignment the dials say).
    function outputVu(dbfs, dbu) { return dbfs + 18 - dbu }

    // Whether the plug-in declares a meter of that kind at all.
    function declares(kind) {
        const list = inserts !== null ? inserts.panelMeters : []
        for (let i = 0; i < list.length; ++i) if (list[i].kind === kind) return true
        return false
    }
    // Whether the plug-in declares a meter of that id (a second gain-reduction
    // meter has kind "other": the finisher's ceiling, "gr_ceiling").
    function hasMeter(id) {
        const list = inserts !== null ? inserts.panelMeters : []
        for (let i = 0; i < list.length; ++i) if (list[i].id === id) return true
        return false
    }
    // A published value by its slot in the plug-in's meter table ({valid, value}); a
    // slot it does not have, or one with no frame yet, is not valid.
    function meterAt(slot) {
        const list = inserts !== null ? inserts.panelMeters : []
        if (slot < 0 || slot >= list.length) return ({ valid: false, value: 0 })
        const v = meterValues[list[slot].id]
        return v !== undefined ? v : ({ valid: false, value: 0 })
    }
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
