// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/output_names.h"

namespace sonora {

namespace {

// "client:playback_AUX7" -> "playback_AUX7"; the device is named apart.
std::string short_name(const std::string& full) {
    const std::size_t colon = full.rfind(':');
    return colon == std::string::npos ? full : full.substr(colon + 1);
}

std::string only_device(const std::vector<backend::PortInfo>& playback) {
    std::string found;
    for (const backend::PortInfo& p : playback) {
        if (found.empty()) {
            found = p.device;
        } else if (p.device != found) {
            return {};
        }
    }
    return found;
}

}  // namespace

std::vector<std::string> output_names_of(const std::vector<backend::PortInfo>& playback,
                                         const std::string& device, uint32_t count) {
    std::vector<std::string> names(count);
    bool found = false;
    for (const backend::PortInfo& p : playback) {
        if (p.device != device || device.empty()) continue;
        found = true;
        if (p.channel < count) names[p.channel] = short_name(p.name);
    }
    if (found) return names;
    // A server that names a card's two sides apart: the only playback device.
    const std::string d = only_device(playback);
    for (const backend::PortInfo& p : playback) {
        if (!d.empty() && p.device == d && p.channel < count) names[p.channel] = short_name(p.name);
    }
    return names;
}

}  // namespace sonora
