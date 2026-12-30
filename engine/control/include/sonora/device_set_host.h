// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session run over a DeviceSet (ADR-0289; plan drivers.multi_interface
// S4). The host is the master's ProcessCallback: each period it brings the
// followers to the master's clock (engine/clock_domain), lays every
// interface's channels end to end in Interface order (InterfaceMap) and
// hands that one block to Session::process(). The session never knows how
// many interfaces there are.
//
// DeviceGone per device (ADR-0007, ADR-0289 §2):
// - a follower gone mid-take: from the period the set says Gone its inputs
//   read silence, the take goes on and is kept, and poll() reports the
//   interface and the master frame it was lost at, once;
// - the master gone: the set is fatal and no callback runs again; poll()
//   reports it, and stop_after_master_loss() stops the transport and closes
//   every take, as a single device's DeviceGone does.
//
// Arming waits for every follower's lock (arm_refusal()).
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/audio_device_set.h"
#include "sonora/clock_domain/clock_domain.h"
#include "sonora/device_alignment.h"
#include "sonora/device_binding.h"
#include "sonora/device_clock_pin.h"
#include "sonora/process_callback.h"
#include "sonora/rt.h"
#include "sonora/session_commands.h"

namespace sonora {

class PlaybackController;
class Session;

// A latency ADR-0019's loopback measured on one interface; it wins over the
// driver's report.
struct MeasuredLatency {
    std::string unit_key;
    uint32_t input_frames = 0;
    uint32_t output_frames = 0;
};

struct DeviceLoss {
    uint32_t number = 0;   // "Interface N"
    bool master = false;
    // The master frame from which its inputs are silence; the master's own
    // loss carries the last frame the session ran.
    uint64_t frame = 0;
};

class DeviceSetHost final : public backend::ProcessCallback {
public:
    // `set` and `session` outlive the host.
    DeviceSetHost(backend::DeviceSet& set, Session& session);
    ~DeviceSetHost();

    DeviceSetHost(const DeviceSetHost&) = delete;
    DeviceSetHost& operator=(const DeviceSetHost&) = delete;

    // Control thread. Opens every interface of `map` (master: map.master())
    // at `rate`, with periods of at most `max_period` frames, and activates
    // the set. Refused, with `error`, by the set or the clock domain.
    bool open(const InterfaceMap& map, uint32_t rate, uint32_t max_period,
              const clock_domain::ServoConfig& servo, std::string& error);
    void close() noexcept;
    // Control thread: opens the set again with `master_key` as the clock
    // master, at the rate and period of the last open(). Refused while a
    // take records, or for a unit not present; on refusal the set that ran
    // is opened again as it was.
    bool set_master(const std::string& master_key, std::string& error);
    bool is_open() const { return open_; }

    // Before open(): what the flat block goes to each period. Default: the
    // session itself; the engine passes the callback that wraps it (the
    // LTC tap), exactly what a single device's backend would call.
    void set_downstream(backend::ProcessCallback* downstream) { downstream_ = downstream; }

    // Control thread, any time after open(): each interface's clock as
    // ADR-0125 reports it, Interface order. A follower on the same locked
    // external source as the master is pinned (ratio 1, a copy); any other
    // is resampled. A list of the wrong length changes nothing.
    void apply_clocks(const std::vector<DeviceClock>& by_interface);

    void process(const backend::AudioBlock& block) noexcept SONORA_RT override;

    const InterfaceMap& map() const { return map_; }
    backend::DeviceSet& devices() { return set_; }
    const backend::DeviceSet& devices() const { return set_; }
    // Device index in the set (0 master, k + 1 follower k) of interface
    // `slot` (map().interfaces() order). Fixed from open().
    uint32_t device_of(uint32_t slot) const { return device_[slot]; }
    clock_domain::ClockDomain* domain() { return domain_.get(); }

    // Control thread. Each interface's latencies in Interface order, with
    // its span of the flat lists: `measured` where the loopback has run,
    // else the driver's report; the follower's ring + resampler as domain.
    std::vector<DeviceLatency> latencies(const std::vector<MeasuredLatency>& measured) const;
    // Aligns the interfaces (ADR-0289 §3.1): the session's input latency
    // becomes the shared round trip, and `playback` (when given) builds its
    // plans with the device pads. False, with `error`, while a take runs.
    bool align(const std::vector<MeasuredLatency>& measured, PlaybackController* playback,
               std::string& error);

    // Control thread. Empty when every follower is locked (or pinned to a
    // shared clock); else the refusal, naming the interface (ADR-0289 §2).
    std::string arm_refusal() const;
    // `inner` behind arm_refusal(): what install_session_commands is given.
    MayRecord gate_record(MayRecord inner) const;
    MayArm gate_arm(MayArm inner) const;

    // Control thread. Losses since the last call, each reported once.
    std::vector<DeviceLoss> poll();
    // The operator's held notice for a loss.
    static std::string loss_notice(const DeviceLoss& loss, uint32_t rate);
    // After the master's loss: stop the transport and close every take, so
    // what was captured is kept. True when a take was stopped.
    bool stop_after_master_loss(std::string& error);

    // Periods refused for being longer than max_period (outputs silenced).
    uint64_t oversize_periods() const { return oversize_.load(std::memory_order_relaxed); }

private:
    static constexpr uint64_t kNotLost = UINT64_MAX;

    backend::DeviceSet& set_;
    Session& session_;
    InterfaceMap map_;
    std::unique_ptr<clock_domain::ClockDomain> domain_;
    backend::ProcessCallback* downstream_ = nullptr;
    uint32_t rate_ = 0;
    uint32_t max_period_ = 0;
    clock_domain::ServoConfig servo_;
    // Read by the threads that ask the backend for its xruns.
    std::atomic<bool> open_{false};

    // Sized by open(); the audio thread only writes through them.
    uint32_t device_[kMaxAlignedDevices] = {};
    std::vector<const float*> inputs_;
    std::vector<float*> outputs_;
    // Followers' outputs: written by the session, then pushed to each
    // follower's FollowerOutput, which its device thread plays.
    std::vector<float> scratch_;

    std::atomic<uint64_t> lost_at_[kMaxAlignedDevices];
    std::atomic<uint64_t> last_frame_{0};
    std::atomic<uint64_t> oversize_{0};
    bool reported_[kMaxAlignedDevices] = {};
    bool master_reported_ = false;
};

}  // namespace sonora
