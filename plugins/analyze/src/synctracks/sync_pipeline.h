// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks pass (ADR-0353 Decision 1) over units of audio that a
// renderer hands it. The session renderer is units.h's, and tests hand it
// synthetic buffers.
//
// Pass 1 renders each unit, finds its onsets and runs the beat pass
// (ADR-0114) on it. The reference is the unit whose beat grid is the most
// confident, weighted by how many strong onsets it has, unless a track or
// the grid is asked for. The song's tempo and key come from the reference.
// Pass 2 renders every other unit again (holding forty tracks of audio at
// once would cost gigabytes), matches its onsets, cuts the deltas into
// stretches and plans the joins.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"

namespace sonora::analyze::synctracks {

struct UnitSpec {
    std::string name;
    std::vector<std::uint64_t> track_ids;
};

class UnitRenderer {
public:
    virtual ~UnitRenderer() = default;
    virtual double rate() const = 0;
    // The unit's members summed to mono over [0, frames) of the timeline.
    virtual bool render(const UnitSpec& unit, std::vector<float>& mono, std::string& error) = 0;
};

struct SyncSettings {
    std::string reference = "auto";  // "auto", "grid", or a track id in decimal
    double max_lag_ms = 60.0;
    double change_ms = 1.5;
    double session_bpm = 120.0;
    int beats_per_bar = 4;
};

// False with `error` when the pass cannot run (no unit, no reference with
// a beat, an unreadable file) or "cancelled". The report lists every unit,
// including those left alone.
bool run_sync(UnitRenderer& renderer, const std::vector<UnitSpec>& units, const SyncSettings& settings,
              const std::atomic<bool>* cancel, const std::function<void(int done, int total)>& progress,
              SyncReport& out, std::string& error);

}  // namespace sonora::analyze::synctracks
