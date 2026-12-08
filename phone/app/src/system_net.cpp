// SPDX-License-Identifier: GPL-3.0-or-later
#include "system_net.h"

#include <arpa/inet.h>
#include <cerrno>
#include <fstream>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <set>
#include <sstream>
#include <string>
#include <sys/random.h>

namespace sonora::phone {

namespace {

// Interfaces the IPv4 default route (destination 0, mask 0) leaves by.
std::set<std::string> default_route_interfaces() {
    std::set<std::string> out;
    std::ifstream routes("/proc/net/route");
    std::string line;
    std::getline(routes, line);   // the column names
    while (std::getline(routes, line)) {
        std::istringstream in(line);
        std::string name, destination, gateway, flags, refcnt, use, metric, mask;
        if (!(in >> name >> destination >> gateway >> flags >> refcnt >> use >> metric >> mask)) continue;
        if (destination == "00000000" && mask == "00000000") out.insert(name);
    }
    return out;
}

}  // namespace

std::vector<InterfaceInfo> list_interfaces() {
    std::vector<InterfaceInfo> out;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return out;
    const std::set<std::string> defaults = default_route_interfaces();
    for (ifaddrs* i = list; i != nullptr; i = i->ifa_next) {
        if (i->ifa_addr == nullptr || i->ifa_addr->sa_family != AF_INET || i->ifa_netmask == nullptr) continue;
        InterfaceInfo info;
        info.name = i->ifa_name != nullptr ? i->ifa_name : "";
        info.address = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr);
        info.mask = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr);
        info.up = (i->ifa_flags & IFF_UP) != 0 && (i->ifa_flags & IFF_RUNNING) != 0;
        info.loopback = (i->ifa_flags & IFF_LOOPBACK) != 0;
        info.default_route = defaults.count(info.name) != 0;
        out.push_back(info);
    }
    freeifaddrs(list);
    return out;
}

bool system_random(uint8_t* out, std::size_t size) {
    std::size_t got = 0;
    while (got < size) {
        const ssize_t n = getrandom(out + got, size - got, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        got += static_cast<std::size_t>(n);
    }
    return true;
}

}  // namespace sonora::phone
