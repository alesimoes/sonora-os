// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The chain's response-publish hooks, one per chain instance (ADR-0272
// amendment 2026-11-17): the main loop's control pass asks each native
// instance with a graph to publish its curves when its parameters changed.
// The main thread only; never the processing thread.

#include "loader.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sonora::plugin_host {

class ResponseHooks {
public:
    // Instance `size()` gets `hook` (possibly empty). Not RT.
    void push(const ResponseHook& hook) { slots_.push_back(Slot{hook, -1}); }
    void clear() { slots_.clear(); }
    std::size_t size() const { return slots_.size(); }
    bool has(std::size_t i) const { return i < slots_.size() && !slots_[i].hook.empty(); }

    // The band curve 1 of instance `i` shows; -1 for none.
    void set_band(std::size_t i, int32_t band) {
        if (i < slots_.size()) slots_[i].band = band < -1 ? -1 : band;
    }

    // One call per hook; a bundle that answers kResponseNone is not asked
    // again. Returns how many published. Allocates nothing.
    uint32_t publish() noexcept {
        uint32_t n = 0;
        for (Slot& s : slots_) {
            if (s.hook.empty()) continue;
            const int32_t r = s.hook.publish(s.hook.context, s.band);
            if (r == plugin::kResponsePublished) ++n;
            if (r == plugin::kResponseNone) s.hook = ResponseHook{};
        }
        return n;
    }

private:
    struct Slot {
        ResponseHook hook;
        int32_t band;
    };
    std::vector<Slot> slots_;
};

}  // namespace sonora::plugin_host
