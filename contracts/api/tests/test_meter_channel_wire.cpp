// SPDX-License-Identifier: GPL-3.0-or-later
//
// Meter channel layout on the wire (ADR-0298, protocol 108):
//   - every MeterChannel round-trips, and the fake's stereo-meter plug-in
//     keeps its channels;
//   - a meter without a channel (every entry before 108) reads Unspecified;
//   - the decoder refuses a channel past kLastMeterChannel, a lone Left and a
//     lone Right, in words naming the plug-in.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"

using namespace sonora::api;
using sonora::api::testing::fake_meter_channel_plugin;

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
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

bool round_trip(const PluginInfo& p, PluginCatalog& back, std::string& error) {
    PluginCatalog c;
    c.generation = 3;
    c.plugins = {p};
    std::string bytes;
    if (!wire::encode(c, bytes, error)) return false;
    return wire::decode(bytes, back, error);
}

std::string refusal(const PluginInfo& p) {
    PluginCatalog back;
    std::string error;
    return round_trip(p, back, error) ? std::string() : error;
}

uint32_t ch(MeterChannel c) { return static_cast<uint32_t>(c); }

void version() {
    CHECK(kProtocolVersion == 119);
    CHECK(kLastMeterChannel == 3);
}

void fake_round_trip() {
    const PluginInfo p = fake_meter_channel_plugin();
    CHECK(meter_channel_problem(p).empty());
    PluginCatalog back;
    std::string error;
    CHECK(round_trip(p, back, error));
    CHECK(back.plugins.size() == 1);
    if (back.plugins.size() != 1) return;
    const auto& m = back.plugins[0].meters;
    CHECK(m.size() == 4);
    if (m.size() != 4) return;
    CHECK(m[0].channel == ch(MeterChannel::Left) && m[0].id == "in_l");
    CHECK(m[1].channel == ch(MeterChannel::Right) && m[1].id == "in_r");
    CHECK(m[2].channel == ch(MeterChannel::Mono));
    CHECK(m[3].channel == ch(MeterChannel::Unspecified));
    CHECK(m[1].max == 6.0f && m[3].max == 24.0f);
}

void every_channel_round_trips() {
    const uint32_t kinds[] = {ch(MeterChannel::Unspecified), ch(MeterChannel::Mono)};
    for (uint32_t c : kinds) {
        PluginInfo p = fake_meter_channel_plugin();
        p.meters[2].channel = c;
        PluginCatalog back;
        std::string error;
        CHECK(round_trip(p, back, error));
        CHECK(back.plugins.size() == 1 && back.plugins[0].meters[2].channel == c);
    }
}

void unspecified_by_default() {
    PluginMeterInfo m;
    CHECK(m.channel == ch(MeterChannel::Unspecified));
}

void refusals() {
    PluginInfo p = fake_meter_channel_plugin();
    p.meters[2].channel = kLastMeterChannel + 1;
    const std::string unknown = refusal(p);
    CHECK(mentions(unknown, "Fake Stereo Meters"));
    CHECK(mentions(unknown, "has a channel this version does not define"));

    p = fake_meter_channel_plugin();
    p.meters[1].channel = ch(MeterChannel::Mono);
    const std::string lone_left = refusal(p);
    CHECK(mentions(lone_left, "Fake Stereo Meters"));
    CHECK(mentions(lone_left, "has a left meter without its right"));

    p = fake_meter_channel_plugin();
    p.meters[0].channel = ch(MeterChannel::Unspecified);
    CHECK(mentions(refusal(p), "has a right meter without its left"));

    // A Right of another kind does not pair with the input's Left.
    p = fake_meter_channel_plugin();
    p.meters[1].channel = ch(MeterChannel::Unspecified);
    p.meters[2].channel = ch(MeterChannel::Right);
    CHECK(mentions(refusal(p), "without its"));
}

}  // namespace

int main() {
    version();
    fake_round_trip();
    every_channel_round_trips();
    unspecified_by_default();
    refusals();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("meter channel wire: ok");
    return 0;
}
