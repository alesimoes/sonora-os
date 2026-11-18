// SPDX-License-Identifier: GPL-3.0-or-later
//
// `--backend multi` (ADR-0289; plan drivers.multi_interface S5): every USB
// interface present, at most eight, opened straight on ALSA as one clock
// domain. Interface 1 (the lowest unit key) is the clock master until
// devices.set_master moves it. The default backends are untouched; this one
// runs only when the engine is started for it.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/alsa_backend.h"
#include "sonora/alsa_device_set.h"
#include "sonora/audio_backend.h"
#include "sonora/device_set_host.h"

namespace sonora {

class Session;

// The --alsa-* options carried over, at the session's rate.
AlsaDeviceSet::Options device_set_options(const AlsaBackend::Options& alsa, uint32_t rate);

// Lives as long as the engine's backend: the host is what the server's
// devices.* commands and the arm gate talk to.
class MultiInterface {
public:
    MultiInterface(Session& session, const AlsaDeviceSet::Options& options);

    // What SwitchableBackend's factory hands out: the set behind the one
    // AudioBackend the engine drives.
    std::unique_ptr<backend::AudioBackend> backend();
    DeviceSetHost& host() { return host_; }

private:
    const uint32_t period_;
    AlsaDeviceSet set_;
    DeviceSetHost host_;
};

// For the start-up checks that only list ports (--tracks auto, the backend
// name): the interfaces as one device's ports; it never opens a stream.
std::unique_ptr<backend::AudioBackend> make_device_set_probe(const AlsaDeviceSet::Options& options);

}  // namespace sonora
