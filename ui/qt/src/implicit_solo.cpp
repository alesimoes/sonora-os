#include "implicit_solo.h"

#include <algorithm>

namespace sonora::ui {
namespace {

using model::Id;

bool feeds(const std::vector<model::Send>& sends, Id output, Id bus) {
    if (output == bus) return true;
    return std::any_of(sends.begin(), sends.end(),
                       [bus](const model::Send& s) { return s.bus == bus; });
}

int bus_index(const model::EditState& e, Id id) {
    for (std::size_t b = 0; b < e.buses.size(); ++b) {
        if (e.buses[b].id == id) return static_cast<int>(b);
    }
    return -1;
}

void push_destinations(std::vector<Id>& work, Id output, const std::vector<model::Send>& sends) {
    work.push_back(output);
    for (const model::Send& sd : sends) work.push_back(sd.bus);
}

}  // namespace

ImplicitSolo implicit_solo(const model::Snapshot& s) {
    const model::EditState& e = *s.edit;
    const std::size_t nt = e.tracks.size();
    const std::size_t nb = e.buses.size();
    ImplicitSolo out{std::vector<bool>(nt, false), std::vector<bool>(nb, false)};

    std::vector<bool> soloed_t(nt, false), soloed_b(nb, false);
    for (std::size_t i = 0; i < nt; ++i) {
        const model::TrackMix* m = s.mix.find(e.tracks[i]->id);
        soloed_t[i] = m != nullptr && m->solo;
    }
    for (const model::BusMix& m : s.mix.buses) {
        const int b = bus_index(e, m.bus);
        if (b >= 0 && m.solo) soloed_b[static_cast<std::size_t>(b)] = true;
    }

    // Downstream: every bus a soloed strip reaches must play, or its solo is silent.
    std::vector<Id> work;
    for (std::size_t i = 0; i < nt; ++i) {
        if (soloed_t[i]) push_destinations(work, e.tracks[i]->output, e.tracks[i]->sends);
    }
    for (std::size_t b = 0; b < nb; ++b) {
        if (soloed_b[b]) push_destinations(work, e.buses[b].output, e.buses[b].sends);
    }
    while (!work.empty()) {
        const int b = bus_index(e, work.back());
        work.pop_back();
        if (b < 0 || out.buses[static_cast<std::size_t>(b)]) continue;
        const model::Bus& bus = e.buses[static_cast<std::size_t>(b)];
        out.buses[static_cast<std::size_t>(b)] = true;
        push_destinations(work, bus.output, bus.sends);
    }

    // Upstream: what feeds a soloed bus, through any chain of buses.
    std::vector<bool> reached_b(soloed_b);
    for (bool grown = true; grown;) {
        grown = false;
        for (std::size_t src = 0; src < nb; ++src) {
            if (reached_b[src]) continue;
            for (std::size_t b = 0; b < nb; ++b) {
                if (reached_b[b] && feeds(e.buses[src].sends, e.buses[src].output, e.buses[b].id)) {
                    reached_b[src] = true;
                    grown = true;
                    break;
                }
            }
        }
    }
    for (std::size_t t = 0; t < nt; ++t) {
        for (std::size_t b = 0; b < nb; ++b) {
            if (reached_b[b] && feeds(e.tracks[t]->sends, e.tracks[t]->output, e.buses[b].id)) {
                out.tracks[t] = true;
            }
        }
    }
    for (std::size_t b = 0; b < nb; ++b) {
        if (reached_b[b] && !soloed_b[b]) out.buses[b] = true;
    }
    // A strip that is soloed itself is lit, not outlined.
    for (std::size_t t = 0; t < nt; ++t) {
        if (soloed_t[t]) out.tracks[t] = false;
    }
    for (std::size_t b = 0; b < nb; ++b) {
        if (soloed_b[b]) out.buses[b] = false;
    }
    return out;
}

}  // namespace sonora::ui
