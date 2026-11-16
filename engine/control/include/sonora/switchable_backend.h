// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio device chosen while the engine runs (ADR-0248, protocol 78). The
// engine holds one AudioBackend for its whole life, this one, and it moves
// the stream between real backends underneath: the old one is deactivated
// (no process() call runs after that), a new one is made, opened on the
// device asked for and activated, and the session's callback carries on
// from it. Never two at once, so the callback never runs concurrently with
// itself, and nothing here is reached from Session::process().
//
// Any-thread members (xruns(), fatal(), buffer_frames(), ...) read the
// backend in use through an atomic pointer. A backend moved away from is
// deactivated and kept, not freed, until this object goes: a reader on the
// state publisher's thread may still hold the pointer it loaded. Switches
// are the operator's, so what is kept stays a handful.
//
// It may hold no backend at all: the engine starts with no device ready
// (no server, a card that is gone) instead of waiting or exiting, and a
// later switch opens one. With none, it reports no ports, no fatal and no
// period, and nothing calls the session.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/audio_device.h"
#include "sonora/audio_backend.h"

namespace sonora {

// What the control server asks of the device in use; tests give a fake.
// Control thread only.
class AudioDeviceSwitch {
public:
    virtual ~AudioDeviceSwitch() = default;
    // Looks for the devices again, with the one in use.
    virtual api::AudioDeviceReport report() = 0;
    // The capture device in use, without looking for the others; empty for
    // none. Cheap enough to ask every housekeeping turn.
    virtual std::string in_use() const = 0;
    // Moves the stream to `device` (empty: the default policy), or refuses
    // with `why` and keeps the device in use. The caller has checked that
    // no take is recording.
    virtual bool switch_to(const std::string& device, std::string& why) = 0;
};

// One entry per PortInfo::device, capture ports first, in the order the
// backend lists them; USB when either side says so.
std::vector<api::AudioDeviceInfo> group_devices(const std::vector<backend::PortInfo>& capture,
                                                const std::vector<backend::PortInfo>& playback);

class SwitchableBackend final : public backend::AudioBackend, public AudioDeviceSwitch {
public:
    // Makes a new, unopened backend of the engine's kind (jack, alsa, fake):
    // one per open, and one to list ports while none is open.
    using Factory = std::function<std::unique_ptr<backend::AudioBackend>()>;

    explicit SwitchableBackend(Factory make);
    ~SwitchableBackend() override;
    SwitchableBackend(const SwitchableBackend&) = delete;
    SwitchableBackend& operator=(const SwitchableBackend&) = delete;

    // --- AudioBackend ---
    std::vector<backend::PortInfo> physical_capture_ports() override;
    std::vector<backend::PortInfo> physical_playback_ports() override;
    // Remembers `config` and `callback` for every later switch, even when it
    // fails: the engine may carry on with no device and open one later.
    bool open(const backend::BackendConfig& config, backend::ProcessCallback& callback,
              std::string& error) override;
    // A backend that opened but would not start is set aside, so the
    // engine carries on with none.
    bool activate(std::string& error) override;
    int connect_inputs_in_order() override;
    int connect_outputs_in_order() override;
    int connected_output_count() const override;
    int connected_input_count() const override;
    bool input_connected(uint32_t index) const override;
    bool choose_capture_device(const std::string& device) override;
    void deactivate() noexcept override;
    uint32_t sample_rate() const override;
    uint32_t buffer_frames() const override;
    uint32_t xruns() const override;
    uint32_t clock_discontinuities() const override;
    bool fatal() const override;
    std::string fatal_reason() const override;
    std::string capture_device() const override;
    uint32_t reported_latency() const override;

    // --- AudioDeviceSwitch ---
    api::AudioDeviceReport report() override;
    std::string in_use() const override { return capture_device(); }
    bool switch_to(const std::string& device, std::string& why) override;

    // With no backend open, opens one on `device` (empty: the default
    // policy) if the device is present; true when one is open after the
    // call. Not an operator's choice, so no refusal is held: the wiring
    // layer tries again every housekeeping period, and an engine started
    // before its audio server or its interface records once they come.
    bool try_open(const std::string& device, std::string& why);
    // Whether a backend is open now.
    bool has_backend() const { return current_.load(std::memory_order_acquire) != nullptr; }
    // Backends set aside so far (switched from, or failed to start).
    std::size_t retired() const { return retired_.size(); }

private:
    backend::AudioBackend* current() const { return current_.load(std::memory_order_acquire); }
    // A new backend opened on `device` and started; false, with `error`,
    // and none installed when it would not.
    bool open_on(const std::string& device, std::string& error);
    void install(std::unique_ptr<backend::AudioBackend> b);
    void retire();
    void ports(std::vector<backend::PortInfo>& capture, std::vector<backend::PortInfo>& playback);

    Factory make_;
    backend::BackendConfig config_{};
    backend::ProcessCallback* callback_ = nullptr;
    std::unique_ptr<backend::AudioBackend> owned_;
    std::atomic<backend::AudioBackend*> current_{nullptr};
    std::vector<std::unique_ptr<backend::AudioBackend>> retired_;
    // Why there is no backend, or none chosen; empty when there is one.
    std::string reason_;
    // The last switch's refusal, until one moves the stream.
    std::string refused_;
};

}  // namespace sonora
