// SPDX-License-Identifier: GPL-3.0-or-later
//
// The consistency rules of a plug-in's meter channels (ADR-0298).
#include "sonora/api/meter_channel.h"

#include "sonora/api/messages.h"

namespace sonora::api {

std::string meter_channel_problem(const PluginInfo& p) {
    for (const PluginMeterInfo& m : p.meters) {
        if (m.channel > kLastMeterChannel) {
            return p.name + " meter " + m.id + " has a channel this version does not define";
        }
    }
    const auto left = static_cast<uint32_t>(MeterChannel::Left);
    const auto right = static_cast<uint32_t>(MeterChannel::Right);
    for (const PluginMeterInfo& m : p.meters) {
        if (m.channel != left && m.channel != right) continue;
        int balance = 0;
        for (const PluginMeterInfo& each : p.meters) {
            if (each.kind != m.kind) continue;
            if (each.channel == left) ++balance;
            if (each.channel == right) --balance;
        }
        if (balance > 0) return p.name + " meter " + m.id + " has a left meter without its right";
        if (balance < 0) return p.name + " meter " + m.id + " has a right meter without its left";
    }
    return {};
}

}  // namespace sonora::api
