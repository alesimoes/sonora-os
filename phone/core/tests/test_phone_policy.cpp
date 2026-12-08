// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone helper's secret and its network policy (ADR-0361 section 5):
// the token is 32 hex characters and new each time, compared in constant
// time; the address is the default route's private one, virtual interfaces
// skipped; a peer outside that subnet is not served.
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <set>
#include <string>
#include <vector>

#include "sonora/phone/net_policy.h"
#include "sonora/phone/token.h"

using namespace sonora::phone;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

uint32_t ip(const char* text) {
    uint32_t a = 0;
    CHECK(parse_ipv4(text, a));
    return a;
}

void tokens_are_long_and_new_each_time() {
    uint8_t counter = 0;
    // A deterministic source standing in for getrandom: every call differs.
    const RandomSource source = [&counter](uint8_t* out, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) out[i] = static_cast<uint8_t>(counter * 31 + i * 7 + 1);
        ++counter;
        return true;
    };
    std::set<std::string> seen;
    for (int i = 0; i < 50; ++i) {
        const std::string t = make_token(source);
        CHECK(t.size() == 32);
        CHECK(t.find_first_not_of("0123456789abcdef") == std::string::npos);
        seen.insert(t);
    }
    CHECK(seen.size() == 50);
    CHECK(make_token([](uint8_t*, std::size_t) { return false; }).empty());
    CHECK(make_token(nullptr).empty());
}

void tokens_compare_exactly() {
    const std::string t = "0123456789abcdef0123456789abcdef";
    CHECK(tokens_equal(t, t));
    CHECK(!tokens_equal(t, t.substr(0, 31)));
    CHECK(!tokens_equal(t, t + "0"));
    CHECK(!tokens_equal(t, "1123456789abcdef0123456789abcdef"));
    CHECK(!tokens_equal(t, ""));
    CHECK(!tokens_equal("", ""));
}

void addresses_parse_strictly() {
    uint32_t a = 0;
    CHECK(parse_ipv4("192.168.1.20", a) && a == 0xC0A80114u);
    CHECK(format_ipv4(a) == "192.168.1.20");
    for (const char* bad : {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1..2.3", "a.b.c.d", "1.2.3.4 "}) {
        CHECK(!parse_ipv4(bad, a));
    }
    CHECK(is_private(ip("10.0.0.1")) && is_private(ip("172.16.0.1")) && is_private(ip("172.31.9.9")));
    CHECK(is_private(ip("192.168.0.1")));
    CHECK(!is_private(ip("172.32.0.1")) && !is_private(ip("8.8.8.8")) && !is_private(ip("127.0.0.1")));
}

void peers_outside_the_subnet_are_not_served() {
    const Ipv4Net net{ip("192.168.1.20"), ip("255.255.255.0")};
    CHECK(in_subnet(ip("192.168.1.77"), net));
    CHECK(!in_subnet(ip("192.168.2.77"), net));
    CHECK(!in_subnet(ip("10.0.0.1"), net));
    const Ipv4Net loop{ip("127.0.0.1"), ip("255.0.0.0")};
    CHECK(in_subnet(ip("127.0.0.1"), loop) && !in_subnet(ip("192.168.1.77"), loop));
}

InterfaceInfo iface(const char* name, const char* address, bool def = false) {
    InterfaceInfo i;
    i.name = name;
    i.address = ip(address);
    i.mask = ip("255.255.255.0");
    i.up = true;
    i.default_route = def;
    return i;
}

void the_address_is_the_default_routes() {
    Ipv4Net out;
    std::string why;
    std::vector<InterfaceInfo> list = {iface("docker0", "172.17.0.1"), iface("enp3s0", "192.168.1.20"),
                                       iface("wlp2s0", "10.1.1.4", true)};
    CHECK(choose_interface(list, out, why) && out.address == ip("10.1.1.4"));

    // A default route through a VPN or a public address: the first physical
    // private interface instead.
    list = {iface("tun0", "10.8.0.2", true), iface("veth12", "192.168.9.1"), iface("enp3s0", "192.168.1.20")};
    CHECK(choose_interface(list, out, why) && out.address == ip("192.168.1.20"));
    list = {iface("enp3s0", "8.8.4.4", true), iface("wlp2s0", "192.168.0.9")};
    CHECK(choose_interface(list, out, why) && out.address == ip("192.168.0.9"));

    InterfaceInfo down = iface("enp3s0", "192.168.1.20", true);
    down.up = false;
    InterfaceInfo lo = iface("lo", "127.0.0.1");
    lo.loopback = true;
    list = {down, lo, iface("virbr0", "192.168.122.1"), iface("wg0", "10.2.0.1"), iface("br-1a2b", "172.18.0.1")};
    why.clear();
    CHECK(!choose_interface(list, out, why) && !why.empty());
    CHECK(!choose_interface({}, out, why));
}

}  // namespace

int main() {
    tokens_are_long_and_new_each_time();
    tokens_compare_exactly();
    addresses_parse_strictly();
    peers_outside_the_subnet_are_not_served();
    the_address_is_the_default_routes();
    if (failures != 0) return 1;
    std::printf("phone_policy: ok\n");
    return 0;
}
