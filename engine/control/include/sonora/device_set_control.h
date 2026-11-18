// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device set on the server's control thread (ADR-0289 §4, protocol
// 102; plan drivers.multi_interface S5): devices.list, devices.set_master
// and devices.measure_latency answered, the standing DeviceSet event kept
// current, and an interface's loss turned into a held notice and the
// report's `lost` list. Every turn the tracks whose interface is missing are
// listed in `unassigned` (S4's bind_tracks), so the interface can name them.
//
// Built only when the engine runs a DeviceSetHost; an engine on one device
// has none of this and does not announce "audio.device_set".
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/device_set.h"
#include "sonora/api/messages.h"
#include "sonora/model/model.h"

namespace sonora {

class CommandRegistry;
class DeviceSetHost;
class PlaybackController;

class DeviceSetControl {
public:
    // How often follow() looks at the bindings again; losses every turn.
    static constexpr uint64_t kReportMs = 500;

    struct Deps {
        // The server's post_event(): kept, and sent to every client.
        std::function<void(const api::EngineEvent&)> post;
        // The open document, for which tracks name a missing unit.
        std::function<model::Snapshot()> snapshot;
        // Where the interface map and the device pads go; may be null.
        PlaybackController* playback = nullptr;
    };

    // `host` outlives the control and is open (or was tried) already.
    DeviceSetControl(DeviceSetHost& host, Deps deps);

    void install(CommandRegistry& registry);
    // Each control turn, with the steady clock in ms.
    void follow(uint64_t now_ms);
    // The event as it stands now; the server announces it at its start.
    void announce();
    api::DeviceSetReport report() const;

private:
    bool set_master(const std::string& unit_key, std::string& why);
    // The map just opened reaches playback and the alignment.
    void opened();
    std::vector<api::UnassignedTracks> unassigned() const;

    DeviceSetHost& host_;
    Deps deps_;
    std::string refused_;                    // held until the next accepted command
    std::vector<api::InterfaceLoss> lost_;   // this activation's
    api::DeviceSetReport said_;
    bool said_once_ = false;
    uint64_t last_report_ms_ = 0;
};

}  // namespace sonora
