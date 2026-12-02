// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/loudness_monitor.h"

#include <cstdint>
#include <string>

namespace sonora::api {

namespace {

bool parse_index(const std::string& text, std::uint32_t& out) {
    if (text.empty() || text.size() > 10) return false;
    std::uint64_t v = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<std::uint64_t>(c - '0');
    }
    if (v > UINT32_MAX) return false;
    out = static_cast<std::uint32_t>(v);
    return true;
}

}  // namespace

std::string encode_monitor_source(const SetLoudnessMonitorSource& source) {
    switch (source.kind) {
        case MonitorSourceKind::Master:
            return "master";
        case MonitorSourceKind::Bus:
            return "bus:" + std::to_string(source.strip_id);
        case MonitorSourceKind::Track:
            return "track:" + std::to_string(source.strip_id);
        case MonitorSourceKind::Off:
            break;
    }
    return "off";
}

bool decode_monitor_source(const std::string& text, SetLoudnessMonitorSource& out,
                           std::string& why) {
    SetLoudnessMonitorSource got;
    if (text == "off") {
        got.kind = MonitorSourceKind::Off;
    } else if (text == "master") {
        got.kind = MonitorSourceKind::Master;
    } else {
        const std::size_t colon = text.find(':');
        const std::string kind = text.substr(0, colon);
        if (kind == "bus") {
            got.kind = MonitorSourceKind::Bus;
        } else if (kind == "track") {
            got.kind = MonitorSourceKind::Track;
        } else {
            why = "the loudness monitor watches off, master, bus:<n> or track:<n>, not \"" +
                  text + "\"";
            return false;
        }
        if (colon == std::string::npos || !parse_index(text.substr(colon + 1), got.strip_id)) {
            why = "\"" + text + "\" needs a strip index, decimal from 0";
            return false;
        }
    }
    out = got;
    return true;
}

}  // namespace sonora::api
