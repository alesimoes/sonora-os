// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0352 on the wire (protocol 117): a plug-in may publish four curves
// where it could publish two. Four round-trip in the telemetry message; a
// fifth is refused by the encoder and by the decoder's count check, so a
// peer never indexes past the cap. The message layout itself is unchanged:
// two curves still encode to the bytes they did.
#include <cstdio>
#include <string>
#include <vector>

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

PluginTelemetry with_curves(std::size_t n) {
    PluginTelemetry t;
    t.insert = 5;
    t.sequence = 3;
    t.meter_mask = 1;
    t.meters = {1.5f};
    for (std::size_t c = 0; c < n; ++c) t.curves.push_back(std::vector<float>(24, float(c) - 1.5f));
    return t;
}

void version_and_cap() {
    CHECK(kProtocolVersion == 136);
    CHECK(wire::kMaxPluginCurves == 4);
    CHECK(wire::kMaxPluginMeters == 16);
}

void four_round_trip() {
    std::string bytes, error;
    const PluginTelemetry t = with_curves(4);
    CHECK(wire::encode(t, bytes, error));
    PluginTelemetry back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.curves.size() == 4 && back.curves == t.curves && back.meters == t.meters);
    // Fewer are as valid as before.
    for (std::size_t n : {0u, 1u, 2u, 3u}) {
        std::string b2;
        CHECK(wire::encode(with_curves(n), b2, error));
        PluginTelemetry r;
        CHECK(wire::decode(b2, r, error) && r.curves.size() == n);
    }
}

// ADR-0396 section 7: sixteen meters, the last slot's bit included.
void sixteen_meters() {
    std::string bytes, error;
    PluginTelemetry t = with_curves(1);
    t.meters.assign(16, -30.0f);
    t.meters[15] = -12.5f;
    t.meter_mask = 0x8001u;
    PluginTelemetry back;
    CHECK(wire::encode(t, bytes, error) && wire::decode(bytes, back, error));
    CHECK(back.meters == t.meters && back.meter_mask == 0x8001u);
    t.meters.push_back(0.0f);
    CHECK(!wire::encode(t, bytes, error));
}

void five_refused() {
    std::string bytes, error;
    CHECK(!wire::encode(with_curves(5), bytes, error));
    CHECK(!error.empty());
}

}  // namespace

int main() {
    version_and_cap();
    four_round_trip();
    sixteen_meters();
    five_refused();
    if (failures == 0) std::printf("test_api_plugin_curves: pass\n");
    return failures == 0 ? 0 : 1;
}
