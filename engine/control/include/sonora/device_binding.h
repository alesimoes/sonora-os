// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tracks bound to audio interfaces (ADR-0289 §4; plan drivers.multi_interface
// S4). The interfaces present are numbered "Interface 1..N" by their
// boot-stable unit key, never by probe order, and their channels are laid
// end to end in that order: "Input 1..N" and "Output 1..N" are the session's
// flat input and output lists, Interface 1's first. A track stores
// {input_unit, input channel}; this turns it into the flat number the
// session captures from, or kUnboundInput when its interface is not there.
//
// Control thread only: everything here allocates.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/audio_device_set.h"
#include "sonora/model/model.h"

namespace sonora {

// A track input that names no channel of the block: the session reads a
// null input for it, so it neither captures nor monitors anything.
inline constexpr uint32_t kUnboundInput = UINT32_MAX;

struct InterfaceSlot {
    std::string unit_key;
    uint32_t number = 0;   // "Interface N"
    uint32_t first_input = 0;
    uint32_t inputs = 0;
    uint32_t first_output = 0;
    uint32_t outputs = 0;
    uint32_t reported_in_latency = 0;
    uint32_t reported_out_latency = 0;
};

class InterfaceMap {
public:
    // No device set: one device, and a track's channel is the session's
    // input as it always was.
    InterfaceMap() = default;
    // `present` in any order. The master is `master_key` when present, else
    // Interface 1 (ADR-0289 §2's default).
    explicit InterfaceMap(std::vector<backend::DeviceInfo> present,
                          const std::string& master_key = {});

    bool empty() const { return slots_.empty(); }
    const std::vector<InterfaceSlot>& interfaces() const { return slots_; }
    const InterfaceSlot* find(const std::string& unit_key) const;
    // Index into interfaces(); 0 when empty.
    uint32_t master() const { return master_; }
    uint32_t total_inputs() const;
    uint32_t total_outputs() const;

    // The flat input of channel `channel` on `unit` (empty: the master's).
    // kUnboundInput when the unit is absent or has no such channel; with no
    // map, `channel` itself.
    uint32_t global_input(const std::string& unit, uint32_t channel) const;
    // Empty when global_input() binds; else why not, for the operator.
    std::string unbound_reason(const std::string& unit, uint32_t channel) const;

    bool operator==(const InterfaceMap& o) const;

private:
    std::vector<InterfaceSlot> slots_;
    uint32_t master_ = 0;
};

// What the interface shows: numbers only, no brand or port name (ADR-0289 §4).
std::string interface_name(uint32_t number);
std::string input_name(uint32_t global);    // 0-based flat input -> "Input N"
std::string output_name(uint32_t global);   // 0-based flat output -> "Output N"

// A track whose interface is missing (or short of the channel it names). It
// opens with input none, keeps its input_unit, and binds again on its own
// once a map holding that unit is set (the Skip of ADR-0289 §4).
struct UnboundTrack {
    model::Id track = 0;
    std::string name;
    std::string unit_key;
    std::string reason;
};

struct BindingReport {
    std::vector<UnboundTrack> unbound;
    // Distinct unit keys the session names that are not present, in the
    // order the tracks name them.
    std::vector<std::string> missing_units;
    bool complete() const { return unbound.empty(); }
};

BindingReport bind_tracks(const model::Snapshot& snapshot, const InterfaceMap& map);

// The held notice for a session opened with interfaces missing; empty when
// every track bound. Names counts and tracks, never a unit key or a brand.
std::string missing_interface_notice(const BindingReport& report);

// Empty when the track at `engine_track` (document order) may be armed under
// `map`; else the refusal naming it.
std::string unbound_arm_refusal(const model::Snapshot& snapshot, const InterfaceMap& map,
                                std::size_t engine_track);

}  // namespace sonora
