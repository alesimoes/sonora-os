// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plugin_insert_counts.h"

#include <algorithm>

#include "sonora/state_publisher.h"

namespace sonora {

namespace {

uint32_t saturate(uint64_t n) { return static_cast<uint32_t>(std::min<uint64_t>(n, UINT32_MAX)); }

}  // namespace

void gather_plugin_counts_into(std::vector<TrackPluginCounts>& out, const PluginCounts* counts,
                               const model::Snapshot& doc, std::size_t track_count) {
    // assign() keeps the capacity: no allocation once the buffer has met the
    // track count.
    out.assign(track_count, TrackPluginCounts{});
    if (counts == nullptr || !doc.edit) return;
    const auto& tracks = doc.edit->tracks;
    for (std::size_t t = 0; t < track_count && t < tracks.size(); ++t) {
        TrackPluginCounts& c = out[t];
        c.touches_lost = saturate(counts->touches_lost(tracks[t]->id));
        for (const model::Insert& in : tracks[t]->inserts) {
            if (in.slot >= api::kInsertSlots) continue;
            c.work_refused[in.slot] = saturate(counts->work_refused(in.id));
            c.touches_unmapped[in.slot] = saturate(counts->param_unmapped(in.id));
            c.latency_frames[in.slot] = counts->insert_latency(in.id);
        }
    }
}

std::vector<TrackPluginCounts> gather_plugin_counts(const PluginCounts* counts,
                                                    const model::Snapshot& doc,
                                                    std::size_t track_count) {
    std::vector<TrackPluginCounts> out;
    gather_plugin_counts_into(out, counts, doc, track_count);
    return out;
}

namespace {

void gather_slots(const PluginCounts& counts, const std::vector<model::Insert>& inserts,
                  TrackPluginCounts& c) {
    for (const model::Insert& in : inserts) {
        if (in.slot >= api::kInsertSlots) continue;
        c.work_refused[in.slot] = saturate(counts.work_refused(in.id));
        c.touches_unmapped[in.slot] = saturate(counts.param_unmapped(in.id));
        c.latency_frames[in.slot] = counts.insert_latency(in.id);
    }
}

}  // namespace

std::vector<TrackPluginCounts> gather_strip_plugin_counts(const PluginCounts* counts,
                                                          const model::Snapshot& doc,
                                                          std::size_t max_buses) {
    std::vector<TrackPluginCounts> out(max_buses + 1);
    if (counts == nullptr || !doc.edit) return out;
    const auto& buses = doc.edit->buses;
    for (std::size_t b = 0; b < max_buses && b < buses.size(); ++b) {
        gather_slots(*counts, buses[b].inserts, out[b]);
    }
    gather_slots(*counts, doc.edit->master_inserts, out.back());
    return out;
}

void publish_strip_plugin_counts(const std::vector<TrackPluginCounts>& counts, StatePublisher& out) {
    BusStateTable& table = out.buses();
    for (std::size_t s = 0; s < counts.size() && s <= table.max_buses(); ++s) {
        const auto row = static_cast<uint32_t>(s + 1 == counts.size() ? table.master() : s);
        for (uint32_t k = 0; k < api::kInsertSlots; ++k) {
            table.set_insert_work_refused(row, k, counts[s].work_refused[k]);
            table.set_insert_touches_unmapped(row, k, counts[s].touches_unmapped[k]);
            table.set_insert_latency(row, k, counts[s].latency_frames[k]);
        }
    }
}

void publish_plugin_counts(const std::vector<TrackPluginCounts>& counts, StatePublisher& out) {
    for (std::size_t t = 0; t < counts.size(); ++t) {
        const auto track = static_cast<uint32_t>(t);
        for (uint32_t k = 0; k < api::kInsertSlots; ++k) {
            out.set_insert_work_refused(track, k, counts[t].work_refused[k]);
            out.set_insert_touches_unmapped(track, k, counts[t].touches_unmapped[k]);
            out.set_insert_latency(track, k, counts[t].latency_frames[k]);
        }
        out.set_track_touches_lost(track, counts[t].touches_lost);
    }
}

std::string memlock_failure_notice(uint64_t failures) {
    if (failures == 0) return std::string();
    return "Plug-in memory could not be locked (" + std::to_string(failures) + " region" +
           (failures == 1 ? "" : "s") +
           "): the locked-memory limit (RLIMIT_MEMLOCK) is too low, so a plug-in's audio"
           " buffers may page-fault and cause dropouts. Raise it to unlimited for the audio"
           " group (memlock in /etc/security/limits.d) and restart the engine";
}

}  // namespace sonora
