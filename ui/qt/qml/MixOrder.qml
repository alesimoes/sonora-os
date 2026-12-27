// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where each card of the Mix window sits (out of MixWindow.qml). A card is
// named by its slot: the tracks' and folder cards' (MixModel::trackSlots),
// then the buses, then the VCAs. Hidden cards close up. With the window's
// groupByOutput, the tracks that feed a bus stand together with that bus's
// return right after them; what feeds the Master follows, then the buses
// nothing feeds. Only places change: the session's track order does not.
import QtQuick

QtObject {
    id: order
    required property Item mix

    // The slots of the tracks and buses in drawing order; empty when the
    // window keeps the session's order.
    readonly property var grouped: {
        const sends = mix.sends
        if (!mix.groupByOutput || sends === null) return []
        const auxes = sends.auxes
        const routes = sends.strips
        const busNamed = (name) => auxes.findIndex(a => a.name === name && a.implicit !== true)
        const out = []
        const placed = {}
        const put = (slot) => {
            if (slot < 0 || placed[slot] === true) return
            placed[slot] = true
            out.push(slot)
        }
        const seen = {}
        const place = (a) => {
            if (seen[a] === true) return
            seen[a] = true
            for (let b = 0; b < auxes.length; ++b) if (b !== a && busNamed(auxes[b].output) === a) place(b)
            let members = 0
            for (let i = 0; i < mix.session.trackCount; ++i) {
                if (i < routes.length && busNamed(routes[i].output) === a) {
                    put(mix.slotOf(i))
                    ++members
                }
            }
            const fed = members > 0 || auxes.some((x, b) => b !== a && busNamed(x.output) === a)
            if (fed) put(mix.slotCount + a)
        }
        for (let a = 0; a < auxes.length; ++a) {
            const parent = busNamed(auxes[a].output)
            const fed = routes.some(r => busNamed(r.output) === a)
                        || auxes.some((x, b) => b !== a && busNamed(x.output) === a)
            if (fed && (parent < 0 || parent === a)) place(a)
        }
        for (let s = 0; s < mix.slotCount + auxes.length; ++s) put(s)
        return out
    }

    function column(slot) {
        const hidden = mix.hiddenSlots
        const at = grouped.indexOf(slot)
        let n = 0
        if (at >= 0) {
            for (let i = 0; i < at; ++i) if (hidden.indexOf(grouped[i]) < 0) ++n
            return n
        }
        for (const h of hidden) if (h < slot) ++n
        return Math.max(slot, 0) - n
    }
}
