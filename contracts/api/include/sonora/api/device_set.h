// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two or more audio interfaces at once on the wire (ADR-0289, protocol 101).
//
//   Command  "devices.list"             no target, no argument: the engine
//                                       looks again and sends the event
//   Command  "devices.set_master"       argument: a unit key; that interface
//                                       becomes the clock master. Refused
//                                       while a take records.
//   Command  "devices.measure_latency"  argument: a unit key; runs ADR-0019's
//                                       loopback on that interface and keeps
//                                       the result for it in the machine's
//                                       interfaces.json
//   Event    EventKind::DeviceSet, after each of them and at start, to every
//            client; flags 0; text = encode_device_set(). It stands: a client
//            that attaches later is sent the latest.
//   Capability "audio.device_set" in Hello::capabilities. An engine without
//            it records from one device (audio.device, ADR-0248) as before.
//
// What changes every period (lock, drift, ring fill, xruns) is in the state
// block's InterfaceState (state_interfaces.h), not here. A refusal is carried
// in the event's `refused` so the interface holds it.
//
// Protocol 102 (ADR-0289 amendment, 2026-11-18) adds two bounded lists so the
// interface can show them without parsing the notice text: `unassigned`, the
// tracks whose interface is missing, grouped by unit, and `lost`, the
// interfaces gone in this activation with the master frame they went at. Both
// are runtime only: never in a session or window file. A 101 engine never
// sends them, so an interface decoding its text sees both empty and keeps the
// text-only notice in `refused`. Both empty encode exactly as 101 did.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/state_interfaces.h"

namespace sonora::api {

inline constexpr const char* kCapabilityDeviceSet = "audio.device_set";
inline constexpr const char* kCommandListDevices = "devices.list";
inline constexpr const char* kCommandSetMasterDevice = "devices.set_master";
inline constexpr const char* kCommandMeasureDeviceLatency = "devices.measure_latency";

struct InterfaceInfo {
    std::string unit_key;           // boot-stable; what the commands name
    uint32_t display_index = 0;     // "Interface N", 1-based, by unit key
    uint32_t in_channels = 0;
    uint32_t out_channels = 0;
    bool master = false;
    uint32_t in_latency = 0;        // frames at the session's rate
    uint32_t out_latency = 0;
    bool latency_measured = false;  // else the driver's report

    bool operator==(const InterfaceInfo& o) const {
        return unit_key == o.unit_key && display_index == o.display_index &&
               in_channels == o.in_channels && out_channels == o.out_channels &&
               master == o.master && in_latency == o.in_latency &&
               out_latency == o.out_latency && latency_measured == o.latency_measured;
    }
};

// Caps the decoder holds a report to; the encoder writes no more.
inline constexpr std::size_t kMaxUnassignedTracks = 1024;   // per unit

// Tracks the session puts on a unit that is not in the set (the Skip of
// ADR-0289 §4.1): they open with input none and bind again once it returns.
struct UnassignedTracks {
    // "Interface N" when the unit is in `interfaces` (present but short of
    // the channel), else 0: a missing unit has no number, so the interface
    // names it by its place in `unassigned`.
    uint32_t display_index = 0;
    std::string unit_key;
    std::vector<uint64_t> tracks;   // model ids, in document order

    bool operator==(const UnassignedTracks& o) const {
        return display_index == o.display_index && unit_key == o.unit_key && tracks == o.tracks;
    }
};

// One interface gone in this activation: the "Interface N lost at <time>"
// banner, held until the set is opened again.
struct InterfaceLoss {
    uint32_t display_index = 0;
    bool master = false;
    // Master frame from which its inputs are silence; the master's own loss
    // carries the last frame the session ran (DeviceSetHost's DeviceLoss).
    uint64_t frame = 0;

    bool operator==(const InterfaceLoss& o) const {
        return display_index == o.display_index && master == o.master && frame == o.frame;
    }
};

struct DeviceSetReport {
    std::string refused;   // the last command's refusal; empty after one that worked
    std::vector<InterfaceInfo> interfaces;   // by display_index
    std::vector<UnassignedTracks> unassigned;   // at most kMaxInterfaces units
    std::vector<InterfaceLoss> lost;             // at most kMaxInterfaces

    bool operator==(const DeviceSetReport& o) const {
        return refused == o.refused && interfaces == o.interfaces &&
               unassigned == o.unassigned && lost == o.lost;
    }
};

// First line: the refusal. Then one tab-separated line per interface. Then,
// only when `unassigned` or `lost` holds anything, an empty line and one
// line per entry: "unassigned\t<index>\t<key>\t<id>,<id>..." and
// "lost\t<index>\t<master 0|1>\t<frame>". Entries past a cap are not
// written. A control byte inside a field is written as a space.
std::string encode_device_set(const DeviceSetReport& report);
// False, with `why`, for text this version does not write: a line of the
// wrong shape, a number that does not parse, more than kMaxInterfaces
// interfaces, an empty key, display indexes that are not 1..N in order, or
// more than one master; after the empty line, an unknown tag, an empty key
// or track list, a zero track id, or more entries than the caps.
bool decode_device_set(const std::string& text, DeviceSetReport& out, std::string& why);

EngineEvent to_event(const DeviceSetReport& report);
// Empty when `e`, a DeviceSet event, is one this version can show; else why
// not. The wire decoder refuses what this refuses.
std::string device_set_event_problem(const EngineEvent& e);

inline CommandRequest list_devices_request() {
    CommandRequest r;
    r.command = kCommandListDevices;
    return r;
}

inline CommandRequest set_master_device_request(const std::string& unit_key) {
    CommandRequest r;
    r.command = kCommandSetMasterDevice;
    r.argument = unit_key;
    return r;
}

inline CommandRequest measure_device_latency_request(const std::string& unit_key) {
    CommandRequest r;
    r.command = kCommandMeasureDeviceLatency;
    r.argument = unit_key;
    return r;
}

}  // namespace sonora::api
