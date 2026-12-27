// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the control thread tells the state publisher about the aux returns
// and the Master's chain (ADR-0244, state layout 10): each strip's insert
// slots and chain latency, and how many buses the document has. Lock-free
// words the control thread stores and the publisher thread loads, sized
// once for the session's buses, as StatePublisher's per-track ones are.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "sonora/api/state_block.h"

namespace sonora {

class BusStateTable {
public:
    // Strip `max_buses` is the Master.
    explicit BusStateTable(uint32_t max_buses);
    BusStateTable(const BusStateTable&) = delete;
    BusStateTable& operator=(const BusStateTable&) = delete;

    uint32_t max_buses() const { return max_buses_; }
    uint32_t master() const { return max_buses_; }

    // --- the control thread; out of range is ignored ---
    void set_bus_count(uint32_t n);
    void set_insert_flags(uint32_t strip, uint32_t slot, uint32_t flags);
    void set_insert_work_refused(uint32_t strip, uint32_t slot, uint32_t count);
    // InsertState::touches_unmapped (state layout 9, #822).
    void set_insert_touches_unmapped(uint32_t strip, uint32_t slot, uint32_t count);
    // InsertState::latency_frames: the insert's own.
    void set_insert_latency(uint32_t strip, uint32_t slot, uint32_t frames);
    void set_latency(uint32_t strip, uint32_t frames);

    // --- the publisher thread ---
    // Fills `out` from the words, `buses` sized max_buses() by the caller
    // once; never allocates. `out.peaks` is the caller's to set.
    void fill(api::MixBusFields& out, std::vector<api::BusFields>& buses) const;

private:
    std::size_t at(uint32_t strip, uint32_t slot) const {
        return std::size_t{strip} * api::kInsertSlots + slot;
    }

    const uint32_t max_buses_;
    std::atomic<uint32_t> bus_count_{0};
    std::unique_ptr<std::atomic<uint32_t>[]> flags_;     // strip * kInsertSlots + slot
    std::unique_ptr<std::atomic<uint32_t>[]> refused_;   // the same index
    std::unique_ptr<std::atomic<uint32_t>[]> unmapped_;  // the same index
    std::unique_ptr<std::atomic<uint32_t>[]> slot_latency_;  // the same index
    std::unique_ptr<std::atomic<uint32_t>[]> latency_;   // per strip
};

}  // namespace sonora
