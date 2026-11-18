// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two or more interfaces seen as the one AudioBackend the engine already
// drives (ADR-0289; plan drivers.multi_interface S5). open() opens every
// interface the DeviceSet finds, through DeviceSetHost, so the clock domain,
// the arm gate, alignment and per-device loss all run; the session sees one
// flat block, Interface 1's channels first. The single-device backends are
// untouched: this one is chosen only when the engine is started for it.
//
// Ports are reported as one device, "Interfaces", numbered globally, so
// select_device() and the output naming see one device as they always did
// (ADR-0289 §4: numbers, never a brand or a card's port name).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/audio_backend.h"
#include "sonora/audio_device_set.h"
#include "sonora/clock_domain/drift_servo.h"

namespace sonora {

class DeviceSetHost;
class InterfaceMap;

inline constexpr const char* kMultiDeviceName = "Interfaces";

// Every interface of `map` as ports of the one device kMultiDeviceName,
// channel = the global number (Interface 1's first).
std::vector<backend::PortInfo> device_set_ports(const InterfaceMap& map, bool capture);

class MultiDeviceBackend final : public backend::AudioBackend {
public:
    // `host` (and the DeviceSet it runs) outlive the backend. `max_period`:
    // the longest period the clock domain is built for.
    MultiDeviceBackend(DeviceSetHost& host, uint32_t max_period,
                       const clock_domain::ServoConfig& servo = {});
    ~MultiDeviceBackend() override;

    std::vector<backend::PortInfo> physical_capture_ports() override;
    std::vector<backend::PortInfo> physical_playback_ports() override;
    bool open(const backend::BackendConfig& config, backend::ProcessCallback& callback,
              std::string& error) override;
    bool activate(std::string& error) override;
    int connect_inputs_in_order() override;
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

private:
    DeviceSetHost& host_;
    const uint32_t max_period_;
    const clock_domain::ServoConfig servo_;
    bool opened_ = false;
};

}  // namespace sonora
