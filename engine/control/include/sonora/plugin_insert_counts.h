// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plug-in hosts' counters the state block carries (ADR-0012 checklist 5;
// state layout 3 and 9): per insert, the worker messages refused and the
// touches of a parameter the session cannot record; per track, the touches
// its host lost on the way. The control thread gathers them from the
// document's inserts after every turn; the publisher copies them on its own
// timer. Never reached from Session::process().
//
// A number the engine knows and does not show is one the engineer finds out
// mid-session: the Notice says each fault once, the block keeps the count.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/state_block.h"
#include "sonora/model/model.h"

namespace sonora {

class StatePublisher;

// What the counts are read from: PluginHosting, or a fake in a test. Every
// count only rises while the session stays open, and starts from 0 when one
// opens (the ids are the session's).
class PluginCounts {
public:
    virtual ~PluginCounts() = default;
    virtual uint64_t work_refused(model::Id insert) const = 0;
    virtual uint64_t param_unmapped(model::Id insert) const = 0;
    virtual uint64_t touches_lost(model::Id track) const = 0;
    // Not a count: the insert's own latency now, in frames; 0 when unknown.
    virtual uint32_t insert_latency(model::Id insert) const = 0;
};

struct TrackPluginCounts {
    uint32_t work_refused[api::kInsertSlots] = {};
    uint32_t touches_unmapped[api::kInsertSlots] = {};
    uint32_t latency_frames[api::kInsertSlots] = {};
    uint32_t touches_lost = 0;
};

// One entry per engine track, the document's track t at index t. Slots the
// document leaves empty, tracks past the document, and every count when
// `counts` is null (no hosting) are 0; a count past 32 bits saturates.
std::vector<TrackPluginCounts> gather_plugin_counts(const PluginCounts* counts,
                                                    const model::Snapshot& doc,
                                                    std::size_t track_count);

// The same into a buffer the caller keeps between turns: once it has met the
// track count, a turn allocates nothing.
void gather_plugin_counts_into(std::vector<TrackPluginCounts>& out, const PluginCounts* counts,
                               const model::Snapshot& doc, std::size_t track_count);

// Hands every entry to the publisher's setters.
void publish_plugin_counts(const std::vector<TrackPluginCounts>& counts, StatePublisher& out);

// The same for the aux returns and the Master's chain (ADR-0244): one entry
// per engine bus up to `max_buses`, the document's buses in display order,
// then the Master's; touches_lost is a track's alone and stays 0.
std::vector<TrackPluginCounts> gather_strip_plugin_counts(const PluginCounts* counts,
                                                          const model::Snapshot& doc,
                                                          std::size_t max_buses);
void publish_strip_plugin_counts(const std::vector<TrackPluginCounts>& counts, StatePublisher& out);

// The notice for plug-in rings the kernel would not lock (RLIMIT_MEMLOCK too
// low, ADR-0237): empty for 0, else what happens and what to change. Said
// loudly, since a host's page fault on the audio path is an unexplained xrun.
std::string memlock_failure_notice(uint64_t failures);

}  // namespace sonora
