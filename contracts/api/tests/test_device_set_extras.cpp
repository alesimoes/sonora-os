// SPDX-License-Identifier: GPL-3.0-or-later
//
// The DeviceSet event's unassigned and lost lines (ADR-0289 amendment of
// 2026-11-18, protocol 102): they round-trip through the codec, a report
// without them is 101's text byte for byte, the caps hold on both sides, and
// what this version cannot show is refused.
#include <cstdint>
#include <cstdio>
#include <string>

#include "sonora/api/device_set.h"
#include "sonora/api/wire.h"

using namespace sonora::api;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    return text.find(what) != std::string::npos;
}

DeviceSetReport one_unit() {
    DeviceSetReport r;
    r.refused = "2 tracks open with no input: an interface is missing";
    r.interfaces = {{std::string("SER1\x01" "1-3:1.0"), 1, 18, 20, true, 112, 98, true}};
    return r;
}

void round_trips_through_the_codec() {
    DeviceSetReport r = one_unit();
    r.unassigned = {{0, std::string("SER2\x01" "1-4:1.0"), {7, 9, 18446744073709551615ULL}},
                    {1, "SER1\x01" "1-3:1.0", {12}}};
    r.lost = {{2, false, 4800123}, {1, true, 0}};
    std::string bytes, why;
    wire::encode(to_event(r), bytes);
    EngineEvent e;
    CHECK(wire::decode(bytes, e, why));
    DeviceSetReport back;
    CHECK(decode_device_set(e.text, back, why));
    CHECK(back == r);
}

void without_extras_the_text_is_101s() {
    const DeviceSetReport r = one_unit();
    const std::string text = encode_device_set(r);
    CHECK(text == r.refused + "\nSER1\x01" "1-3:1.0\t1\t18\t20\t1\t112\t98\t1");
    DeviceSetReport back;
    std::string why;
    CHECK(decode_device_set(text, back, why));
    CHECK(back.unassigned.empty() && back.lost.empty());
    // An entry the decoder could not show is never written.
    DeviceSetReport hollow = one_unit();
    hollow.unassigned = {{0, "K", {}}, {0, "", {3}}};
    CHECK(encode_device_set(hollow) == text);
}

void the_caps_hold() {
    DeviceSetReport r;
    for (uint32_t u = 0; u < kMaxInterfaces + 2; ++u) {
        UnassignedTracks t;
        t.unit_key = "K" + std::to_string(u);
        for (uint64_t id = 1; id <= kMaxUnassignedTracks + 5; ++id) t.tracks.push_back(id);
        r.unassigned.push_back(t);
        r.lost.push_back({u + 1, false, u});
    }
    DeviceSetReport back;
    std::string why;
    CHECK(decode_device_set(encode_device_set(r), back, why));
    CHECK(back.unassigned.size() == kMaxInterfaces && back.lost.size() == kMaxInterfaces);
    CHECK(back.unassigned.front().tracks.size() == kMaxUnassignedTracks);
    CHECK(back.unassigned.back().tracks.back() == kMaxUnassignedTracks);
}

void refused_by_the_decoder() {
    auto refused = [](const std::string& text, const char* what) {
        DeviceSetReport out;
        std::string why;
        const bool no = !decode_device_set(text, out, why);
        if (!no || !mentions(why, what)) std::fprintf(stderr, "  said: %s\n", why.c_str());
        return no && mentions(why, what);
    };
    const std::string head = "\nK\t1\t2\t2\t1\t0\t0\t0\n";
    CHECK(refused(head, "nothing after"));
    CHECK(refused(head + "\nsolo\t1", "unknown tag"));
    CHECK(refused(head + "\nunassigned\t0\t\t3", "unassigned"));
    CHECK(refused(head + "\nunassigned\t0\tK\t", "unassigned"));
    CHECK(refused(head + "\nunassigned\t0\tK\t3,0", "unassigned"));
    CHECK(refused(head + "\nunassigned\t0\tK\t3,x", "unassigned"));
    CHECK(refused(head + "\nunassigned\t0\tK\t18446744073709551616", "unassigned"));
    CHECK(refused(head + "\nlost\t0\t0\t5", "lost"));
    CHECK(refused(head + "\nlost\t2\tyes\t5", "lost"));
    CHECK(refused(head + "\nlost\t2\t0", "lost"));
    std::string many = head;
    for (uint32_t i = 0; i <= kMaxInterfaces; ++i) many += "\nlost\t2\t0\t" + std::to_string(i);
    CHECK(refused(many, "caps"));
    std::string ids = head + "\nunassigned\t0\tK\t1";
    for (std::size_t i = 0; i < kMaxUnassignedTracks; ++i) ids += ",1";
    CHECK(refused(ids, "caps"));
    // The interface lines above the empty one are still checked.
    CHECK(refused("\nK\t2\t2\t2\t1\t0\t0\t0\n\nlost\t2\t0\t5", "Interface 2, not 1"));
}

}  // namespace

int main() {
    round_trips_through_the_codec();
    without_extras_the_text_is_101s();
    the_caps_hold();
    refused_by_the_decoder();
    if (failures == 0) std::printf("device_set_extras: all passed\n");
    return failures == 0 ? 0 : 1;
}
