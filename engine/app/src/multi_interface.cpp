// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/multi_interface.h"

#include "sonora/device_binding.h"
#include "sonora/multi_device_backend.h"

namespace sonora {
namespace {

class DeviceSetProbe final : public backend::AudioBackend {
public:
    explicit DeviceSetProbe(const AlsaDeviceSet::Options& options) : set_(options) {}
    std::vector<backend::PortInfo> physical_capture_ports() override {
        return device_set_ports(InterfaceMap(set_.enumerate()), true);
    }
    std::vector<backend::PortInfo> physical_playback_ports() override {
        return device_set_ports(InterfaceMap(set_.enumerate()), false);
    }
    bool open(const backend::BackendConfig&, backend::ProcessCallback&, std::string& error) override {
        error = "the interfaces' port list opens no stream";
        return false;
    }
    bool activate(std::string& error) override {
        error = "the interfaces' port list opens no stream";
        return false;
    }
    int connect_inputs_in_order() override { return 0; }
    int connected_input_count() const override { return 0; }
    bool input_connected(uint32_t) const override { return false; }
    bool choose_capture_device(const std::string&) override { return false; }
    void deactivate() noexcept override {}
    uint32_t sample_rate() const override { return 0; }
    uint32_t buffer_frames() const override { return 0; }
    uint32_t xruns() const override { return 0; }
    uint32_t clock_discontinuities() const override { return 0; }
    bool fatal() const override { return false; }
    std::string fatal_reason() const override { return {}; }

private:
    AlsaDeviceSet set_;
};

}  // namespace

AlsaDeviceSet::Options device_set_options(const AlsaBackend::Options& alsa, uint32_t rate) {
    AlsaDeviceSet::Options o;
    o.period_frames = alsa.period_frames;
    o.periods = alsa.periods;
    o.rt_priority = alsa.rt_priority;
    o.rate = rate;
    return o;
}

MultiInterface::MultiInterface(Session& session, const AlsaDeviceSet::Options& options)
    : period_(options.period_frames), set_(options), host_(set_, session) {}

// The clock domain is built for the period asked; a card that grants a
// longer one is refused by name at arm (ClockDomain::open_refusal), since a
// domain sized for any period would carry that much more latency always.
std::unique_ptr<backend::AudioBackend> MultiInterface::backend() {
    return std::make_unique<MultiDeviceBackend>(host_, period_);
}

std::unique_ptr<backend::AudioBackend> make_device_set_probe(const AlsaDeviceSet::Options& options) {
    return std::make_unique<DeviceSetProbe>(options);
}

}  // namespace sonora
