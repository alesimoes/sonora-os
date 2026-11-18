// SPDX-License-Identifier: GPL-3.0-or-later
//
// The DeviceSet event's text (ADR-0289, protocol 101). Its own file so
// wire.cpp does not grow; wire.cpp only asks device_set_event_problem().
#include "sonora/api/device_set.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sonora::api {

namespace {

constexpr std::size_t kInterfaceFields = 8;

// Only the separators are replaced: a unit key may hold other control bytes
// (alsa_card_unit()'s \x01), and changing one would name another unit.
void put_field(std::string& out, const std::string& field) {
    for (const char c : field) out.push_back(c == '\t' || c == '\n' || c == '\r' ? ' ' : c);
}

std::vector<std::string> split(const std::string& line, char sep) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = line.find(sep, start);
        if (end == std::string::npos) {
            parts.push_back(line.substr(start));
            return parts;
        }
        parts.push_back(line.substr(start, end - start));
        start = end + 1;
    }
}

bool parse_u32(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 10) return false;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    if (v > UINT32_MAX) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

bool parse_flag(const std::string& s, bool& out) {
    if (s != "0" && s != "1") return false;
    out = s == "1";
    return true;
}

void put_number(std::string& out, uint32_t v) {
    out.push_back('\t');
    out += std::to_string(v);
}

bool parse_interface(const std::vector<std::string>& f, InterfaceInfo& d) {
    if (f.size() != kInterfaceFields || f[0].empty()) return false;
    d.unit_key = f[0];
    return parse_u32(f[1], d.display_index) && parse_u32(f[2], d.in_channels) &&
           parse_u32(f[3], d.out_channels) && parse_flag(f[4], d.master) &&
           parse_u32(f[5], d.in_latency) && parse_u32(f[6], d.out_latency) &&
           parse_flag(f[7], d.latency_measured);
}

}  // namespace

std::string encode_device_set(const DeviceSetReport& r) {
    std::string out;
    put_field(out, r.refused);
    std::size_t n = 0;
    for (const InterfaceInfo& d : r.interfaces) {
        if (n++ == kMaxInterfaces) break;
        out.push_back('\n');
        put_field(out, d.unit_key);
        put_number(out, d.display_index);
        put_number(out, d.in_channels);
        put_number(out, d.out_channels);
        out += d.master ? "\t1" : "\t0";
        put_number(out, d.in_latency);
        put_number(out, d.out_latency);
        out += d.latency_measured ? "\t1" : "\t0";
    }
    return out;
}

bool decode_device_set(const std::string& text, DeviceSetReport& out, std::string& why) {
    const std::vector<std::string> lines = split(text, '\n');
    if (lines.front().find('\t') != std::string::npos) {
        why = "a device set report whose first line is not one refusal";
        return false;
    }
    if (lines.size() - 1 > kMaxInterfaces) {
        why = "a device set report of " + std::to_string(lines.size() - 1) +
              " interfaces, over the cap of " + std::to_string(kMaxInterfaces);
        return false;
    }
    DeviceSetReport r;
    r.refused = lines.front();
    std::size_t masters = 0;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        InterfaceInfo d;
        if (!parse_interface(split(lines[i], '\t'), d)) {
            why = "interface line " + std::to_string(i) +
                  " is not \"key, index, inputs, outputs, master, in latency, out latency, "
                  "measured\"";
            return false;
        }
        if (d.display_index != i) {
            why = "interface line " + std::to_string(i) + " is Interface " +
                  std::to_string(d.display_index) + ", not " + std::to_string(i);
            return false;
        }
        masters += d.master ? 1 : 0;
        r.interfaces.push_back(std::move(d));
    }
    if (masters > 1) {
        why = "a device set report with " + std::to_string(masters) + " clock masters";
        return false;
    }
    out = std::move(r);
    why.clear();
    return true;
}

EngineEvent to_event(const DeviceSetReport& report) {
    EngineEvent e;
    e.kind = EventKind::DeviceSet;
    e.text = encode_device_set(report);
    return e;
}

std::string device_set_event_problem(const EngineEvent& e) {
    if (e.flags != 0) return "a device set event with flags " + std::to_string(e.flags);
    DeviceSetReport r;
    std::string why;
    decode_device_set(e.text, r, why);
    return why;
}

}  // namespace sonora::api
