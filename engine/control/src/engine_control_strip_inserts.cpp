// SPDX-License-Identifier: GPL-3.0-or-later
//
// The aux returns' and the Master's insert chains in the state block
// (ADR-0244): EngineControlServer::show_inserts() for the strips that are not
// tracks, kept out of engine_control_server.cpp, which is long enough.
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/engine_control_server.h"
#include "sonora/model/insert_strips.h"
#include "sonora/plan_builder.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_insert_counts.h"
#include "sonora/state_publisher.h"

namespace sonora {

void EngineControlServer::publish_strip_inserts(
    const model::Snapshot& doc, const char* no_hosting, std::set<uint64_t>& in_chain,
    const std::function<void(uint64_t, const std::string&)>& say) {
    BusStateTable& table = publisher_->buses();
    const auto& buses = doc.edit->buses;
    table.set_bus_count(static_cast<uint32_t>(buses.size()));
    const auto strip = [&](uint32_t row, const std::string& name,
                           const std::vector<model::Insert>& inserts) {
        uint32_t flags[api::kInsertSlots] = {};
        for (const model::Insert& in : inserts) {
            if (in.slot >= api::kInsertSlots) continue;
            const model::InsertMix* m = doc.mix.find_insert(in.id);
            uint32_t hosted = 0;
            if (!hosting_) hosted = api::kInsertFaulted;
            else if (in.active) hosted = hosting_->insert_flags(in.id);
            flags[in.slot] = api::kInsertPresent | hosted | (in.active ? api::kInsertActive : 0u) |
                             (m != nullptr && m->bypass ? api::kInsertBypassed : 0u);
            if (!in.active) continue;
            std::string text;
            if (!hosting_) {
                text = in.plugin.name + " (" + name + ", slot " +
                       std::string(1, static_cast<char>('A' + in.slot)) + ") is not running: " +
                       no_hosting;
            } else if (auto f = hosting_->faults().find(in.id); f != hosting_->faults().end()) {
                text = f->second;
            }
            if (text.empty()) continue;
            in_chain.insert(in.id);
            if (auto shown = fault_text_.find(in.id); shown != fault_text_.end() && shown->second == text) {
                continue;
            }
            say(in.id, text);
        }
        for (uint32_t k = 0; k < api::kInsertSlots; ++k) table.set_insert_flags(row, k, flags[k]);
    };
    // A row past the document's buses is cleared, so a removed bus leaves
    // no slot standing for the next one to take that row.
    static const std::vector<model::Insert> kNone;
    for (uint32_t b = 0; b < table.max_buses(); ++b) {
        if (b < buses.size()) {
            strip(b, buses[b].name, buses[b].inserts);
        } else {
            strip(b, std::string(), kNone);
        }
    }
    strip(table.master(), "Master", doc.edit->master_inserts);
    // The counters as #822 gathers a track's.
    publish_strip_plugin_counts(gather_strip_plugin_counts(hosting_.get(), doc, table.max_buses()),
                                *publisher_);
}

uint64_t EngineControlServer::plugin_refused_total() const {
    if (!hosting_) return 0;
    const model::Snapshot doc = document_->current();
    uint64_t total = 0;
    const auto add = [&total](const std::vector<TrackPluginCounts>& all) {
        for (const TrackPluginCounts& c : all) {
            for (uint32_t k = 0; k < api::kInsertSlots; ++k) total += c.work_refused[k];
        }
    };
    add(gather_plugin_counts(hosting_.get(), doc, session_.tracks().size()));
    add(gather_strip_plugin_counts(hosting_.get(), doc, publisher_->buses().max_buses()));
    return total;
}

uint64_t EngineControlServer::plugin_late_total() {
    if (hosting_) {
        hosting_->late_chains_into(late_chains_);
        late_plugins_.sample(session_.transport().state() != TransportState::Stopped, late_chains_);
    }
    return late_plugins_.total();
}

void EngineControlServer::follow_late_plugins() {
    plugin_late_total();
    const std::vector<LateChain> late = late_plugins_.take_roll();
    if (late.empty()) return;
    const model::EditState& edit = *document_->current().edit;
    std::vector<std::pair<std::string, uint64_t>> named;
    for (const LateChain& c : late) {
        std::string name = "Master";
        for (const auto& t : edit.tracks) {
            if (t->id == c.strip) name = t->name;
        }
        for (const model::Bus& b : edit.buses) {
            if (b.id == c.strip) name = b.name;
        }
        named.emplace_back(std::move(name), c.blocks);
    }
    api::EngineEvent e;
    e.kind = api::EventKind::Notice;
    e.text = late_plugins_notice(named);
    // As the hosts' other notices: a count of one roll, not a standing state.
    post_transient(e);
}

void EngineControlServer::publish_strip_latency(const PlanReport& report) {
    BusStateTable& table = publisher_->buses();
    for (uint32_t b = 0; b < table.max_buses(); ++b) {
        table.set_latency(b, b < report.bus_latency.size() ? report.bus_latency[b] : 0);
    }
    table.set_latency(table.master(), report.master_latency);
}

}  // namespace sonora
