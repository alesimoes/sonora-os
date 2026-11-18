// SPDX-License-Identifier: GPL-3.0-or-later
//
// DeviceSet straight on ALSA (ADR-0289; plan drivers.multi_interface S5):
// every interface opened as its own mmap duplex with its own SCHED_FIFO
// thread, so each runs on its own hardware clock. The master's thread calls
// the engine's ProcessCallback; a follower's thread only hands its period to
// the engine's DeviceStream (a ring copy, engine/clock_domain).
//
// Why ALSA and not a PipeWire or JACK client per unit: a client of one
// graph runs on that graph's one driver, which already resamples every
// other unit behind our back with a delay we are not told (ADR-0289 §1,
// route A). Opening the units directly is the plan's fallback route, and
// the only one where the per-unit clocks reach the engine as they are.
// Whether PipeWire can give each unit its own driver is measurement R1 on
// the owner's hardware; until then this is the route. Like AlsaBackend, it
// needs the cards free: a card PipeWire holds refuses to open, by name.
//
// Units are named by alsa_card_unit() (serial, then USB path): the same on
// every boot, never the card index or id, which follow probe order.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/alsa_device.h"
#include "sonora/audio_device_set.h"

namespace sonora {

class AlsaDeviceSet final : public backend::DeviceSet {
public:
    struct Options {
        uint32_t period_frames = 128;
        uint32_t periods = 2;
        int rt_priority = 70;
        // The rate enumerate() reports for a card that offers it; a card
        // that does not reports one it offers, and open() refuses it.
        uint32_t rate = 48000;
        // Only USB cards: the onboard codec is not an interface to record
        // from beside them (and runs a clock of its own nobody chose).
        bool usb_only = true;
    };
    // The unit key of a card; empty when it cannot be told (then the card
    // is left out). Production: alsa_card_unit(card.id), made printable.
    using UnitKeyOf = std::function<std::string(const alsa::CardInfo&)>;

    explicit AlsaDeviceSet(const Options& options);
    // `system` is libasound's in production; tests pass a fake.
    AlsaDeviceSet(const Options& options, std::unique_ptr<alsa::System> system, UnitKeyOf key_of);
    ~AlsaDeviceSet() override;
    AlsaDeviceSet(const AlsaDeviceSet&) = delete;
    AlsaDeviceSet& operator=(const AlsaDeviceSet&) = delete;

    std::vector<backend::DeviceInfo> enumerate() override;
    bool open(const backend::DeviceSetConfig& config, backend::ProcessCallback& master,
              const std::vector<backend::DeviceStream*>& followers, std::string& error) override;
    bool activate(std::string& error) override;
    void deactivate() noexcept override;

    uint32_t device_count() const override;
    uint32_t sample_rate() const override;
    uint32_t buffer_frames() const override;
    uint64_t frames(uint32_t device) const noexcept SONORA_RT override;
    uint32_t xruns(uint32_t device) const noexcept SONORA_RT override;
    backend::DeviceState state(uint32_t device) const noexcept SONORA_RT override;
    bool fatal() const override;
    std::string fatal_reason() const override;

    // The card id ("UMC1820_1") behind an open device, for messages and
    // the clock controls; empty past device_count().
    std::string card_of(uint32_t device) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// alsa_card_unit() with its separator made printable: the key travels in
// tab-separated wire text, which writes a control byte as a space and so
// could not name the unit back.
std::string printable_unit_key(const std::string& raw);

}  // namespace sonora
