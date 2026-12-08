// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/phone/net_policy.h"

#include <initializer_list>

namespace sonora::phone {

namespace {

bool usable(const InterfaceInfo& i) {
    return i.up && !i.loopback && !is_virtual_name(i.name) && is_private(i.address) &&
           i.mask != 0;
}

bool starts_with(const std::string& s, const char* prefix) {
    return s.compare(0, std::string(prefix).size(), prefix) == 0;
}

}  // namespace

bool is_private(uint32_t a) {
    return (a >> 24) == 10 || (a >> 20) == ((172u << 4) | 1u) || (a >> 16) == ((192u << 8) | 168u);
}

bool in_subnet(uint32_t peer, const Ipv4Net& net) {
    return (peer & net.mask) == (net.address & net.mask);
}

bool is_virtual_name(const std::string& name) {
    for (const char* p : {"docker", "veth", "virbr", "br-", "tun", "tap", "wg", "lo"}) {
        if (starts_with(name, p)) return true;
    }
    return false;
}

bool choose_interface(const std::vector<InterfaceInfo>& interfaces, Ipv4Net& out,
                      std::string& why) {
    const InterfaceInfo* pick = nullptr;
    for (const InterfaceInfo& i : interfaces) {
        if (i.default_route && usable(i)) {
            pick = &i;
            break;
        }
    }
    for (const InterfaceInfo& i : interfaces) {
        if (pick == nullptr && usable(i)) pick = &i;
    }
    if (pick == nullptr) {
        why = "this computer has no local network address; connect it to your network first";
        return false;
    }
    out.address = pick->address;
    out.mask = pick->mask;
    return true;
}

std::string format_ipv4(uint32_t a) {
    return std::to_string(a >> 24) + "." + std::to_string((a >> 16) & 0xff) + "." +
           std::to_string((a >> 8) & 0xff) + "." + std::to_string(a & 0xff);
}

bool parse_ipv4(const std::string& text, uint32_t& out) {
    uint32_t value = 0;
    int parts = 0;
    std::size_t at = 0;
    while (parts < 4) {
        std::size_t digits = 0;
        uint32_t part = 0;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9' && digits < 3) {
            part = part * 10 + static_cast<uint32_t>(text[at] - '0');
            ++at;
            ++digits;
        }
        if (digits == 0 || part > 255) return false;
        value = (value << 8) | part;
        ++parts;
        if (parts < 4) {
            if (at >= text.size() || text[at] != '.') return false;
            ++at;
        }
    }
    if (at != text.size()) return false;
    out = value;
    return true;
}

}  // namespace sonora::phone
