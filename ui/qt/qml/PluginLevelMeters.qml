// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in's input and output level meters, drawn as the strips draw theirs
// (ui.meter_notation, ADR-0298): the dBFS scale, ticks, and an "M" or "L" "R"
// label under each bar. The plug-in's own min..max is ignored for drawing
// (one scale for every dB meter); it stays on the wire.
//
// Which meters share a bar pair: the plug-in's declared `channel` (Left and
// Right of one kind, in slot order, are a stereo pair; Mono is one bar). For
// meters that declare nothing, counting: one of a kind is mono, two are L, R
// in slot order, more are named rows (`rows`), never
// guessed at. Meters of another unit than dB are not levels and stay rows.
import QtQuick
import Sonora

Row {
    id: pl
    property var meters: []        // InsertModel.panelMeters
    property var values: ({})      // InsertModel.panelMeterValues
    // The bars' height (the panel fits it to the room it has) and whether
    // any level is arriving: with none, the column stays and is dimmed, each
    // group reading "no data", so the layout does not jump when data starts.
    property real meterHeight: 110
    property bool live: true
    // Height of everything in a group but its bars: the title and the readout.
    readonly property real chrome: Theme.textCaption + Theme.textSmall + 12
    opacity: live ? 1 : 0.45

    // channel: 0 unspecified, 1 mono, 2 left, 3 right (api::MeterChannel).
    function build(list) {
        const out = []
        const rows = []
        for (const kind of ["input", "output"]) {
            const ms = list.filter(m => m.kind === kind && m.unit === "dB")
            const lefts = ms.filter(m => m.channel === 2)
            const rights = ms.filter(m => m.channel === 3)
            const pairs = Math.min(lefts.length, rights.length)
            for (let i = 0; i < pairs; ++i)
                out.push({ kind: kind, title: lefts[i].name, ids: [lefts[i].id, rights[i].id] })
            for (const m of ms.filter(m => m.channel === 1))
                out.push({ kind: kind, title: m.name, ids: [m.id] })
            for (const m of lefts.slice(pairs).concat(rights.slice(pairs))) rows.push(m.id)
            const rest = ms.filter(m => m.channel === 0)
            if (rest.length === 1) out.push({ kind: kind, title: rest[0].name, ids: [rest[0].id] })
            else if (rest.length === 2)
                out.push({ kind: kind, title: rest[0].name, ids: [rest[0].id, rest[1].id] })
            else for (const m of rest) rows.push(m.id)
        }
        return { groups: out, rows: rows }
    }
    readonly property var built: build(meters)
    readonly property var groups: built.groups
    // Every id a group draws; the panel does not draw these as rows too.
    readonly property var groupedIds: groups.reduce((a, g) => a.concat(g.ids), [])
    spacing: Theme.space3

    Repeater {
        model: pl.groups
        Column {
            id: grp
            required property var modelData
            readonly property var vals: modelData.ids.map(id => pl.values[id] ?? ({ valid: false }))
            objectName: "pluginLevelGroup_" + modelData.kind
            spacing: 2
            Text {
                objectName: "pluginLevelTitle"
                text: grp.modelData.title
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
            }
            LevelMeter {
                objectName: "pluginLevel_" + grp.modelData.ids[0]
                width: implicitWidth
                height: pl.meterHeight
                channels: grp.modelData.ids.length
                barWidth: 8
                monoWidth: 12
                showTicks: true
                showLabels: true
                levels: grp.vals.map(v => v.valid === true ? v.value : -200)
                levelsValid: grp.vals.every(v => v.valid === true)
            }
            // The readout's width is reserved for the widest value it can show
            // ("-00.0 dB" per channel), so the group, and the meters beside it,
            // stop moving as the level crosses -10 dB or reads "no data".
            TextMetrics {
                id: widest
                font: readout.font
                text: grp.vals.map(() => "-00.0 dB").join("  ")
            }
            Text {
                id: readout
                objectName: "pluginLevelReadout"
                width: Math.max(implicitWidth, widest.width)
                text: grp.vals.every(v => v.valid === true) ? grp.vals.map(v => v.text).join("  ") : "no data"
                color: grp.vals.every(v => v.valid === true) ? Theme.text : Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
        }
    }
}
