// SPDX-License-Identifier: GPL-3.0-or-later
//
// Contract file (ADR-0007 §4.2, §6; ADR-0289). Owners: rt-engineer and
// driver-engineer jointly. Two or more audio interfaces at once.
//
// One device of the set is the clock master: its period drives the engine's
// ProcessCallback, exactly as AudioBackend's one device does. Every other
// device is a follower: its backend thread hands each period to a
// DeviceStream, whose only job is to copy the period into (and out of) the
// engine's preallocated SPSC rings. The engine resamples followers to the
// master's clock and folds their fixed latency into delay compensation
// (engine/clock_domain, ADR-0289 §2-§3); none of that is the backend's.
//
// AudioBackend (audio_backend.h) is unchanged and stays the single-device
// case: an engine that knows nothing of DeviceSet runs as it did, and a
// one-device set behaves as that backend.
//
// No backend's own headers may appear here (ADR-0008).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/process_callback.h"

namespace sonora::backend {

// The state block carries a fixed array of this many (ADR-0289 §4); a
// machine with more interfaces opens the first eight by unit key.
inline constexpr std::size_t kMaxDevices = 8;
// Longer keys are refused: the key travels on the wire and in session files.
inline constexpr std::size_t kMaxUnitKeyBytes = 256;

// A hardware unit, by a key that is the same on every boot (for ALSA,
// alsa_card_unit()). Never a card index or a server's node name, which
// change with probe order.
struct DeviceId {
    std::string unit_key;
    bool operator==(const DeviceId& o) const { return unit_key == o.unit_key; }
    bool operator!=(const DeviceId& o) const { return !(*this == o); }
    bool operator<(const DeviceId& o) const { return unit_key < o.unit_key; }
};

// Empty when `key` can name a unit; else why not. Tab, newline and NUL are
// refused because the key is a field of tab-separated wire text.
inline std::string unit_key_problem(const std::string& key) {
    if (key.empty()) return "a unit key is never empty";
    if (key.size() > kMaxUnitKeyBytes) return "a unit key is at most 256 bytes";
    for (const char c : key) {
        if (c == '\0' || c == '\t' || c == '\n' || c == '\r') {
            return "a unit key holds no tab, newline or NUL";
        }
    }
    return {};
}

struct DeviceInfo {
    DeviceId id;
    // "Interface N" in the interface: 1-based rank of the unit key among the
    // devices present, so it never depends on probe order.
    uint32_t display_index = 0;
    uint32_t in_channels = 0;
    uint32_t out_channels = 0;
    // The rate the device runs at now; open() refuses a set whose devices
    // cannot all run at the session's rate (ADR-0289 §5: no per-device rate).
    uint32_t sample_rate = 0;
    // What the driver reports, in frames, converters excluded: the fallback
    // until ADR-0019's loopback measures the unit.
    uint32_t reported_in_latency = 0;
    uint32_t reported_out_latency = 0;
};

// Numbers display_index 1..N by unit key, in place, and sorts by it.
inline void number_devices(std::vector<DeviceInfo>& devices) {
    for (std::size_t i = 1; i < devices.size(); ++i) {
        for (std::size_t j = i; j > 0 && devices[j].id < devices[j - 1].id; --j) {
            std::swap(devices[j], devices[j - 1]);
        }
    }
    for (std::size_t i = 0; i < devices.size(); ++i) {
        devices[i].display_index = static_cast<uint32_t>(i + 1);
    }
}

// Append-only: the state block publishes it as a number.
enum class DeviceState : uint32_t {
    Closed = 0,    // not opened, or deactivated
    Running = 1,   // periods arrive
    // Unplugged or failed for good (ADR-0007 DeviceGone, per device). No
    // period of it starts after state() first says so; a master gone also
    // makes fatal() true. Never returns to Running in the same activation.
    Gone = 2,
};
inline constexpr uint32_t kLastDeviceState = static_cast<uint32_t>(DeviceState::Gone);

// Implemented by the engine, one per follower device; called by the backend
// on that device's own real-time thread, never concurrently with itself, but
// concurrently with the master's ProcessCallback. CLAUDE.md's rules apply:
// it only copies `block`'s inputs into a preallocated SPSC ring and fills
// its outputs from one, counting a short ring as an overrun, never waiting.
class DeviceStream {
public:
    virtual void transfer(const AudioBlock& block) noexcept SONORA_RT = 0;

protected:
    ~DeviceStream() = default;
};

struct DeviceSetConfig {
    std::string client_name;
    uint32_t required_rate = 0;
    DeviceId master;
    // Distinct, none the master, at most kMaxDevices - 1. Device index i
    // below is 0 for the master and k + 1 for followers[k].
    std::vector<DeviceId> followers;
};

// Empty when `config` can open over `present`; else the refusal, naming the
// device. Shared so every DeviceSet and its fake refuse alike.
inline std::string device_set_config_problem(const std::vector<DeviceInfo>& present,
                                             const DeviceSetConfig& config) {
    if (config.followers.size() + 1 > kMaxDevices) {
        return "at most " + std::to_string(kMaxDevices) + " interfaces open at once";
    }
    std::vector<DeviceId> all{config.master};
    all.insert(all.end(), config.followers.begin(), config.followers.end());
    for (std::size_t i = 0; i < all.size(); ++i) {
        const std::string why = unit_key_problem(all[i].unit_key);
        if (!why.empty()) return why;
        for (std::size_t j = 0; j < i; ++j) {
            if (all[j] == all[i]) return "interface \"" + all[i].unit_key + "\" is named twice";
        }
        const DeviceInfo* found = nullptr;
        for (const DeviceInfo& d : present) {
            if (d.id == all[i]) found = &d;
        }
        if (found == nullptr) return "interface \"" + all[i].unit_key + "\" is not present";
        if (found->sample_rate != config.required_rate) {
            return "Interface " + std::to_string(found->display_index) + " runs at " +
                   std::to_string(found->sample_rate) + " Hz, not the session's " +
                   std::to_string(config.required_rate) + " Hz";
        }
    }
    return {};
}

// Everything here is called from one non-real-time control thread unless a
// member says otherwise.
class DeviceSet {
public:
    virtual ~DeviceSet() = default;

    // The devices present, numbered by number_devices(). Looks again on every
    // call, so a unit plugged in since shows.
    virtual std::vector<DeviceInfo> enumerate() = 0;

    // Opens every device of `config` at its required rate with one period
    // size. `master` receives the master's periods; `followers[k]` those of
    // config.followers[k] (same size). All must outlive the activation.
    // Refuses, with `error`, what device_set_config_problem() refuses, or a
    // device that will not open; on refusal nothing stays open.
    virtual bool open(const DeviceSetConfig& config, ProcessCallback& master,
                      const std::vector<DeviceStream*>& followers, std::string& error) = 0;
    virtual bool activate(std::string& error) = 0;
    // After return no callback of any device runs or will run. Idempotent.
    virtual void deactivate() noexcept = 0;

    // Opened devices: 1 + followers. Fixed from open().
    virtual uint32_t device_count() const = 0;
    // Fixed from open(); every device runs it.
    virtual uint32_t sample_rate() const = 0;
    // The period, in frames, every device runs; 0 before the first.
    virtual uint32_t buffer_frames() const = 0;

    // Per device, any thread, the audio thread included: lock-free atomics,
    // no lock, no allocation, no system call (SONORA_RT, ADR-0289
    // amendment 2026-11-18). An index past device_count() reads 0 / Closed.
    // The device's own frame clock since activate(): the hardware's count,
    // which drifts against the master's. The engine's drift servo reads it.
    virtual uint64_t frames(uint32_t device) const noexcept SONORA_RT = 0;
    virtual uint32_t xruns(uint32_t device) const noexcept SONORA_RT = 0;
    virtual DeviceState state(uint32_t device) const noexcept SONORA_RT = 0;

    // The master gone, or the set unable to go on. Followers going never
    // make it fatal: their state() says Gone and the take goes on.
    virtual bool fatal() const = 0;
    // Control thread only: allocates.
    virtual std::string fatal_reason() const = 0;
};

}  // namespace sonora::backend
