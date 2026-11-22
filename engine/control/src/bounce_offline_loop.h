// SPDX-License-Identifier: GPL-3.0-or-later
// The offline render a bounce writes and the mix agent measures: a private
// Session plays the document on the calling thread (a worker's), never the
// live one, with its inserts in render hosts when `hooks.inserts` allows
// (ADR-0305), and hands each block of [range.start, range.end) to a target.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "bounce_range.h"
#include "sonora/bounce.h"
#include "sonora/model/model.h"

namespace sonora::bounce_detail {

class OfflineTarget {
public:
    virtual ~OfflineTarget() = default;
    // Once the render is ready to roll, before the first add().
    virtual bool open(std::string& error) = 0;
    virtual bool add(const float* l, const float* r, std::size_t n, std::string& error) = 0;
    // The render failed or was cancelled after open().
    virtual void abandon() = 0;
};

// Rolled blocks in a row that kept no frame. After a seek a few are lead-in;
// a playhead that never reaches the next frame to keep (it jumped back, or
// stands) would roll forever with the progress frozen, so past `limit` the
// render ends with a reason instead (counted in blocks, never in time).
class RollWatch {
public:
    explicit RollWatch(uint64_t limit) : limit_(limit) {}
    void kept() { idle_ = 0; }
    // False once more than `limit` blocks in a row kept nothing.
    bool idle() { return ++idle_ <= limit_; }

private:
    uint64_t limit_;
    uint64_t idle_ = 0;
};

// The caller has refused what offline_inserts_problem() names. False, with
// `error`, on failure or cancel (`hooks.cancel`, settle and pacing included).
bool render_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                    const RangePlan& range, const BounceHooks& hooks, OfflineTarget& target,
                    std::string& error);

}  // namespace sonora::bounce_detail
