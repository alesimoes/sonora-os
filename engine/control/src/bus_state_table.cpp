// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bus_state_table.h"

namespace sonora {

BusStateTable::BusStateTable(uint32_t max_buses)
    : max_buses_(max_buses),
      flags_(new std::atomic<uint32_t>[(std::size_t{max_buses} + 1) * api::kInsertSlots]),
      refused_(new std::atomic<uint32_t>[(std::size_t{max_buses} + 1) * api::kInsertSlots]),
      unmapped_(new std::atomic<uint32_t>[(std::size_t{max_buses} + 1) * api::kInsertSlots]),
      slot_latency_(new std::atomic<uint32_t>[(std::size_t{max_buses} + 1) * api::kInsertSlots]),
      latency_(new std::atomic<uint32_t>[std::size_t{max_buses} + 1]) {
    for (std::size_t i = 0; i < (std::size_t{max_buses} + 1) * api::kInsertSlots; ++i) {
        flags_[i].store(0, std::memory_order_relaxed);
        refused_[i].store(0, std::memory_order_relaxed);
        unmapped_[i].store(0, std::memory_order_relaxed);
        slot_latency_[i].store(0, std::memory_order_relaxed);
    }
    for (std::size_t i = 0; i <= max_buses; ++i) latency_[i].store(0, std::memory_order_relaxed);
}

void BusStateTable::set_bus_count(uint32_t n) {
    bus_count_.store(n < max_buses_ ? n : max_buses_, std::memory_order_relaxed);
}

void BusStateTable::set_insert_flags(uint32_t strip, uint32_t slot, uint32_t flags) {
    if (strip <= max_buses_ && slot < api::kInsertSlots) {
        flags_[at(strip, slot)].store(flags, std::memory_order_relaxed);
    }
}

void BusStateTable::set_insert_work_refused(uint32_t strip, uint32_t slot, uint32_t count) {
    if (strip <= max_buses_ && slot < api::kInsertSlots) {
        refused_[at(strip, slot)].store(count, std::memory_order_relaxed);
    }
}

void BusStateTable::set_insert_touches_unmapped(uint32_t strip, uint32_t slot, uint32_t count) {
    if (strip <= max_buses_ && slot < api::kInsertSlots) {
        unmapped_[at(strip, slot)].store(count, std::memory_order_relaxed);
    }
}

void BusStateTable::set_insert_latency(uint32_t strip, uint32_t slot, uint32_t frames) {
    if (strip <= max_buses_ && slot < api::kInsertSlots) {
        slot_latency_[at(strip, slot)].store(frames, std::memory_order_relaxed);
    }
}

void BusStateTable::set_latency(uint32_t strip, uint32_t frames) {
    if (strip <= max_buses_) latency_[strip].store(frames, std::memory_order_relaxed);
}

void BusStateTable::fill(api::MixBusFields& out, std::vector<api::BusFields>& buses) const {
    const uint32_t n = bus_count_.load(std::memory_order_relaxed);
    const auto strip = [&](uint32_t s, api::InsertFields* slots) {
        for (uint32_t k = 0; k < api::kInsertSlots; ++k) {
            slots[k].flags = flags_[at(s, k)].load(std::memory_order_relaxed);
            slots[k].work_refused = refused_[at(s, k)].load(std::memory_order_relaxed);
            slots[k].touches_unmapped = unmapped_[at(s, k)].load(std::memory_order_relaxed);
            slots[k].latency_frames = slot_latency_[at(s, k)].load(std::memory_order_relaxed);
        }
    };
    for (uint32_t b = 0; b < n && b < buses.size(); ++b) {
        buses[b].latency_frames = latency_[b].load(std::memory_order_relaxed);
        strip(b, buses[b].inserts);
    }
    out.bus_count = n < buses.size() ? n : static_cast<uint32_t>(buses.size());
    out.buses = buses.data();
    out.master_latency_frames = latency_[max_buses_].load(std::memory_order_relaxed);
    strip(max_buses_, out.master_inserts);
}

}  // namespace sonora
