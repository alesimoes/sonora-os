// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which address the helper binds and which peers it serves (ADR-0361
// section 5). IPv4 addresses are host-order integers here; the platform
// edge converts. No socket code: phone/app enumerates the interfaces.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sonora::phone {

struct Ipv4Net {
    uint32_t address = 0;
    uint32_t mask = 0;
};

struct InterfaceInfo {
    std::string name;
    uint32_t address = 0;
    uint32_t mask = 0;
    bool up = false;
    bool loopback = false;
    bool default_route = false;   // the IPv4 default route leaves through it
};

// 10/8, 172.16/12, 192.168/16.
bool is_private(uint32_t address);
bool in_subnet(uint32_t peer, const Ipv4Net& net);
// docker, veth, virbr, br-, tun, tap, wg, lo: never where a phone is.
bool is_virtual_name(const std::string& name);

// The default-route interface if it is up, physical and private, else the
// first such interface in the list. False when there is none; `why` then
// says so in the window's words.
bool choose_interface(const std::vector<InterfaceInfo>& interfaces, Ipv4Net& out,
                      std::string& why);

std::string format_ipv4(uint32_t address);
// Dotted quad only, four parts of 0..255; false otherwise.
bool parse_ipv4(const std::string& text, uint32_t& out);

}  // namespace sonora::phone
