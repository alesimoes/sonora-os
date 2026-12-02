// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads the scope ring once per interface tick (ADR-0354 section 2) and says
// what is new since the last tick. The copy itself is the adapter's
// (copy_latest, which drops pairs overwritten during the read); this class
// keeps the bookkeeping the picture depends on:
//   - how many of the pairs are new, and how many were overwritten unseen
//     because the interface was slower than the engine;
//   - a source switch (generation change, or a count that went backwards: a
//     new engine), after which nothing from before may be drawn;
//   - staleness: the engine is gone, or has stopped writing. Counted in
//     ticks, never in wall-clock time, so a test needs no clock.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "loudness/monitor_types.h"

namespace sonora::ui {

class ScopeReader {
public:
    // Fills `out` with the latest pairs; false when there is no ring to read.
    using Fetch = std::function<bool(ScopeCopy& out)>;

    // Ticks without a new pair after which the scope is called stale: half a
    // second at 60 frames per second. A silent source still writes pairs, so
    // a count that does not move means the engine stopped.
    static constexpr int kStaleTicks = 30;

    explicit ScopeReader(Fetch fetch) : fetch_(std::move(fetch)) {}

    // One tick. `alive` is the engine's heartbeat: a dead engine is stale at
    // once, whatever the ring last said.
    void poll(bool alive);

    // The latest pairs, oldest first; the last fresh() of them are new.
    const std::vector<ScopePair>& pairs() const { return copy_.pairs; }
    std::size_t fresh() const { return fresh_; }
    // Pairs written since the previous tick that were overwritten before this
    // read; a hint that the interface fell behind, never an error.
    uint64_t lost() const { return lost_; }
    // True for the one tick on which the source changed.
    bool generationChanged() const { return changed_; }
    bool stale() const { return stale_; }
    uint64_t generation() const { return copy_.generation; }
    MonitorKind kind() const { return copy_.kind; }
    uint64_t sourceId() const { return copy_.source_id; }
    uint32_t sampleRate() const { return copy_.sample_rate; }
    uint32_t decimation() const { return copy_.decimation; }

private:
    Fetch fetch_;
    ScopeCopy copy_;
    bool have_ = false;
    std::size_t fresh_ = 0;
    uint64_t lost_ = 0;
    bool changed_ = false;
    bool stale_ = true;
    int idle_ = kStaleTicks;
};

}  // namespace sonora::ui
