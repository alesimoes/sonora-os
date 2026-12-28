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
    function spec(key) { return specs[key] !== undefined ? specs[key] : ({ name: key, origin: 0, defaultPosition: 0, labels: [], choices: [] }) }
    // What the control does, in words; empty for a parameter nobody wrote one for.
    function help(key) { return Words.help(key, Words.unit(has)) }
    // What the control says where it stands: AS Channel's filters read "off"
    // at the end of their travel (below 20 Hz, above 16 kHz; channel.h), not
    // the frequency parked there.
    function shownText(key) { return offAt(key, now(key).position) ? "off" : now(key).text }
    function offAt(key, position) {
        if (!has("filter_pos")) return false
        return (key === "hpf_freq" && position < 0.0648) || (key === "lpf_freq" && position > 0.9342)
    }
    function hint(key) {
        const m = spec(key)
        const parts = [m.name + ": " + shownText(key)]
        const what = help(key)
        if (what !== "") parts.push(what)
        if (m.defaultText !== undefined && m.defaultText !== "")
            parts.push("Default " + (offAt(key, m.defaultPosition) ? "off" : m.defaultText))
        parts.push("Double-click: type a value. Alt-click: default. Wheel: adjust, Shift: fine")
        return parts.join("\n")
    }

    // A control that belongs to some channels of a head only: `channels` are
    // the steps of "channel" that play it, empty for one every channel plays.
    function channelIdle(channels) {
        return channels.length > 0 && has("channel") && channels.indexOf(now("channel").step) < 0
    }
    // Touching an idle control selects its channel first, so it is never
    // turned without being heard.
    function wakeChannel(channels) { if (channelIdle(channels)) pick("channel", channels[0]) }

    // Keys that move with a key (AS Stereo Lock's LINK BANDS), as a function
    // of it; null: none. All of them in the gesture of the one, so one undo.
    property var companions: null
    function followers(key) { return companions !== null ? companions(key) : [] }

    // The operator set `key` by hand: once a gesture, at its end. A value that
    // arrives from anywhere else (automation, an analysis) does not say so.
    signal edited(string key)
    property string moving: ""

    function begin() { moving = ""; inserts.paramBegin() }
    function move(key, position) {
        moving = key
        inserts.paramPosition(key, position)
        for (const other of followers(key)) inserts.paramPosition(other, position)
    }
    function end() {
        inserts.paramEnd()
        const key = moving
        moving = ""
        if (key !== "") edited(key)
    }
    function reset(key) {
        const others = followers(key)
        if (others.length === 0) { inserts.paramReset(key); edited(key); return }
        begin()
        for (const each of [key].concat(others)) inserts.paramPosition(each, spec(each).defaultPosition)
        moving = key
        end()
    }
    function pick(key, step) {
        if (followers(key).length === 0) { inserts.paramStep(key, step); edited(key); return }
        const last = Math.max(1, spec(key).labels.length - 1)
        begin()
        move(key, step / last)
        end()
    }
    // A typed value; the followers take the position it was accepted at.
    function typed(key, text) {
        if (inserts.paramSetText(key, text) !== true) return false
        const others = followers(key)
        if (others.length > 0) {
            begin()
            for (const other of others) inserts.paramPosition(other, now(key).position)
            end()
        }
        edited(key)
        return true
    }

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
    // One point of a published curve, or NaN: no such curve, no frame yet, or a
    // point the plug-in marks as no reading.
    function curveValue(id, index) {
        const data = inserts !== null ? inserts.panelCurveData[id] : undefined
        return data !== undefined && index >= 0 && index < data.length ? data[index] : NaN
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
