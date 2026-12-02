// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the loudness monitor's regions sit in a state block (layout 14,
// ADR-0354): after the kMaxInterfaces InterfaceState entries, one
// MonitorTapState, then one ScopeRing. Every region is a multiple of 64
// bytes, so each starts on a cache line.
#pragma once

#include <cstddef>
#include <cstdint>

#include "sonora/api/scope_ring.h"
#include "sonora/api/state_block.h"

namespace sonora::api {

static_assert(sizeof(InterfaceState) % 64 == 0, "the tap starts on a cache line");
static_assert(sizeof(MonitorTapState) % 64 == 0, "the scope ring starts on a cache line");

inline std::size_t state_monitor_tap_offset(uint32_t capacity_tracks, uint32_t capacity_buses) {
    return state_header_bytes() + std::size_t{capacity_tracks} * sizeof(TrackState) +
           std::size_t{capacity_buses} * sizeof(BusState) +
           std::size_t{kMaxInterfaces} * sizeof(InterfaceState);
}

inline MonitorTapState* state_monitor_tap(void* block, uint32_t capacity_tracks,
                                          uint32_t capacity_buses) {
    return reinterpret_cast<MonitorTapState*>(static_cast<unsigned char*>(block) +
                                              state_monitor_tap_offset(capacity_tracks,
                                                                       capacity_buses));
}
inline const MonitorTapState* state_monitor_tap(const void* block, uint32_t capacity_tracks,
                                                uint32_t capacity_buses) {
    return reinterpret_cast<const MonitorTapState*>(
        static_cast<const unsigned char*>(block) +
        state_monitor_tap_offset(capacity_tracks, capacity_buses));
}

inline ScopeRing* state_scope_ring(void* block, uint32_t capacity_tracks,
                                   uint32_t capacity_buses) {
    return reinterpret_cast<ScopeRing*>(
        reinterpret_cast<unsigned char*>(state_monitor_tap(block, capacity_tracks,
                                                           capacity_buses)) +
        sizeof(MonitorTapState));
}
inline const ScopeRing* state_scope_ring(const void* block, uint32_t capacity_tracks,
                                         uint32_t capacity_buses) {
    return reinterpret_cast<const ScopeRing*>(
        reinterpret_cast<const unsigned char*>(state_monitor_tap(block, capacity_tracks,
                                                                 capacity_buses)) +
        sizeof(MonitorTapState));
}

// A reader's way in from the header alone (UI side: StateView's block).
inline const ScopeRing* state_scope_ring(const StateHeader& header) {
    return state_scope_ring(&header, header.capacity_tracks, header.capacity_buses);
}
inline const MonitorTapState* state_monitor_tap(const StateHeader& header) {
    return state_monitor_tap(&header, header.capacity_tracks, header.capacity_buses);
}

// The decimation for a session rate: round(rate / 12 kHz), at least 1.
constexpr uint32_t scope_decimation(uint32_t sample_rate) {
    const uint32_t d = (sample_rate + kScopeTargetRate / 2) / kScopeTargetRate;
    return d == 0 ? 1 : d;
}

}  // namespace sonora::api
