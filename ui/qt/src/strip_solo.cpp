// SPDX-License-Identifier: GPL-3.0-or-later
#include "strip_solo.h"

#include <utility>
#include <vector>

#include "sonora/model/operations.h"

namespace sonora::ui {

using namespace model;

namespace {

BusMix bus_mix(const Snapshot& s, Id bus) {
    const BusMix* m = s.mix.find_bus(bus);
    if (m != nullptr) return *m;
    BusMix fresh;
    fresh.bus = bus;
    return fresh;
}

bool submit_all(TimelineDocument& doc, std::vector<Member> ops, const char* label,
                std::string& why) {
    if (ops.empty()) return true;
    Compound c;
    c.label = label;
    c.ops = std::move(ops);
    return doc.submit(c, why);
}

bool& field(BusMix& m, BusSwitch which) { return which == BusSwitch::Solo ? m.solo : m.mute; }

}  // namespace

bool solo_only(TimelineDocument& doc, Id strip, std::string& why) {
    const Snapshot& s = doc.snapshot();
    bool found = false;
    bool soloed = false;
    bool others = false;
    const auto see = [&](Id id, bool solo) {
        if (id == strip) {
            found = true;
            soloed = solo;
        } else {
            others = others || solo;
        }
    };
    for (const auto& t : s.edit->tracks) {
        const TrackMix* m = s.mix.find(t->id);
        see(t->id, m != nullptr && m->solo);
    }
    for (const Bus& b : s.edit->buses) see(b.id, bus_mix(s, b.id).solo);
    if (!found) {
        why = "that strip is gone";
        return false;
    }
    const bool on = !soloed || others;
    std::vector<Member> ops;
    for (const auto& t : s.edit->tracks) {
        const TrackMix* m = s.mix.find(t->id);
        const bool want = on && t->id == strip;
        if (m == nullptr || m->solo == want) continue;
        TrackMix v = *m;
        v.solo = want;
        ops.push_back(SetMix{v});
    }
    for (const Bus& b : s.edit->buses) {
        BusMix v = bus_mix(s, b.id);
        const bool want = on && b.id == strip;
        if (v.solo == want) continue;
        v.solo = want;
        ops.push_back(SetBusMix{v});
    }
    return submit_all(doc, std::move(ops), "Solo", why);
}

bool set_every_bus(TimelineDocument& doc, BusSwitch which, bool on, std::string& why) {
    const Snapshot& s = doc.snapshot();
    std::vector<Member> ops;
    for (const Bus& b : s.edit->buses) {
        BusMix v = bus_mix(s, b.id);
        if (field(v, which) == on) continue;
        field(v, which) = on;
        ops.push_back(SetBusMix{v});
    }
    return submit_all(doc, std::move(ops), which == BusSwitch::Solo ? "Solo" : "Mute", why);
}

bool toggle_bus_alone(TimelineDocument& doc, Id bus, BusSwitch which, std::string& why) {
    BusMix v = bus_mix(doc.snapshot(), bus);
    field(v, which) = !field(v, which);
    return doc.submit(SetBusMix{v}, why);
}

}  // namespace sonora::ui
