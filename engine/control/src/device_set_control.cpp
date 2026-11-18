// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/device_set_control.h"

#include <utility>

#include "sonora/api/state_interfaces.h"
#include "sonora/command.h"
#include "sonora/device_binding.h"
#include "sonora/device_set_host.h"
#include "sonora/playback_controller.h"

namespace sonora {

DeviceSetControl::DeviceSetControl(DeviceSetHost& host, Deps deps) : host_(host), deps_(std::move(deps)) {
    opened();
}

void DeviceSetControl::install(CommandRegistry& registry) {
    // Each one ends in the event, refusal or not: the refusal is held in the
    // Interfaces panel until the next command that works.
    const auto answer = [this](bool ok, const std::string& why) {
        refused_ = ok ? std::string() : why;
        announce();
        return ok;
    };
    registry.install(api::kCommandListDevices,
                     ExplainingHandler([answer](const CommandContext&, std::string& why) {
                         why.clear();
                         return answer(true, why);
                     }));
    registry.install(api::kCommandSetMasterDevice,
                     ExplainingHandler([this, answer](const CommandContext& ctx, std::string& why) {
                         return answer(set_master(ctx.argument, why), why);
                     }));
    registry.install(api::kCommandMeasureDeviceLatency,
                     ExplainingHandler([answer](const CommandContext&, std::string& why) {
                         why = "measuring one interface's round trip is not available yet; its "
                               "latency is the driver's report until it is";
                         return answer(false, why);
                     }));
}

bool DeviceSetControl::set_master(const std::string& unit_key, std::string& why) {
    if (unit_key.empty()) {
        why = "name the interface to make the clock master";
        return false;
    }
    if (host_.is_open() && host_.map().interfaces()[host_.map().master()].unit_key == unit_key) return true;
    if (!host_.set_master(unit_key, why)) return false;
    // A new activation: the losses of the last one no longer stand.
    lost_.clear();
    opened();
    return true;
}

void DeviceSetControl::opened() {
    if (!host_.is_open()) return;
    if (deps_.playback != nullptr) deps_.playback->set_interfaces(host_.map());
    std::string why;
    // Refused only while a take runs, which no open happens under.
    host_.align({}, deps_.playback, why);
}

void DeviceSetControl::follow(uint64_t now_ms) {
    const uint32_t rate = host_.devices().sample_rate();
    bool changed = false;
    for (const DeviceLoss& loss : host_.poll()) {
        if (lost_.size() < api::kMaxInterfaces) lost_.push_back({loss.number, loss.master, loss.frame});
        api::EngineEvent notice;
        notice.kind = api::EventKind::Notice;
        notice.text = DeviceSetHost::loss_notice(loss, rate);
        if (deps_.post) deps_.post(notice);
        changed = true;
    }
    if (!changed && said_once_ && now_ms - last_report_ms_ < kReportMs) return;
    last_report_ms_ = now_ms;
    if (!(report() == said_)) announce();
}

void DeviceSetControl::announce() {
    said_ = report();
    said_once_ = true;
    if (deps_.post) deps_.post(api::to_event(said_));
}

std::vector<api::UnassignedTracks> DeviceSetControl::unassigned() const {
    std::vector<api::UnassignedTracks> out;
    if (!deps_.snapshot || !host_.is_open()) return out;
    const BindingReport binding = bind_tracks(deps_.snapshot(), host_.map());
    for (const UnboundTrack& t : binding.unbound) {
        api::UnassignedTracks* group = nullptr;
        for (auto& g : out) {
            if (g.unit_key == t.unit_key) group = &g;
        }
        if (group == nullptr) {
            if (out.size() >= api::kMaxInterfaces) continue;
            api::UnassignedTracks g;
            g.unit_key = t.unit_key;
            const InterfaceSlot* slot = host_.map().find(t.unit_key);
            g.display_index = slot != nullptr ? slot->number : 0;
            out.push_back(std::move(g));
            group = &out.back();
        }
        if (group->tracks.size() < api::kMaxUnassignedTracks) group->tracks.push_back(t.track);
    }
    return out;
}

api::DeviceSetReport DeviceSetControl::report() const {
    api::DeviceSetReport r;
    r.refused = refused_;
    const InterfaceMap map = host_.is_open() ? host_.map() : InterfaceMap(host_.devices().enumerate());
    const auto& slots = map.interfaces();
    for (uint32_t s = 0; s < slots.size() && s < api::kMaxInterfaces; ++s) {
        api::InterfaceInfo i;
        i.unit_key = slots[s].unit_key;
        i.display_index = slots[s].number;
        i.in_channels = slots[s].inputs;
        i.out_channels = slots[s].outputs;
        i.master = s == map.master();
        i.in_latency = slots[s].reported_in_latency;
        i.out_latency = slots[s].reported_out_latency;
        i.latency_measured = false;
        r.interfaces.push_back(std::move(i));
    }
    r.unassigned = unassigned();
    r.lost = lost_;
    return r;
}

}  // namespace sonora
