// SPDX-License-Identifier: GPL-3.0-or-later
//
// The banded panel layout hint on the wire (ADR-0308, protocol 107):
//   - the fake's banded plug-in round-trips with every layout field;
//   - an entry without a layout round-trips as kind None, every field empty;
//   - each inconsistency band_layout_problem() names is refused by the
//     decoder, in words naming the plug-in.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"

using namespace sonora::api;
using sonora::api::testing::fake_band_plugin;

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
    c.generation = 7;
    c.plugins = {p};
    std::string bytes;
    if (!wire::encode(c, bytes, error)) return false;
    return wire::decode(bytes, back, error);
}

// What the decoder says of `p`, or "" when it accepts it.
std::string refusal(const PluginInfo& p) {
    PluginCatalog back;
    std::string error;
    return round_trip(p, back, error) ? std::string() : error;
}

void version() { CHECK(kProtocolVersion == 120); }

void banded_round_trip() {
    const PluginInfo p = fake_band_plugin();
    CHECK(band_layout_problem(p).empty());
    PluginCatalog back;
    std::string error;
    CHECK(round_trip(p, back, error));
    CHECK(back.plugins.size() == 1);
    if (back.plugins.size() != 1) return;
    const PluginBandLayout& l = back.plugins[0].layout;
    CHECK(l.kind == uint32_t(PluginLayoutKind::Bands));
    CHECK(l.count_param == "bands" && l.count_base == 3 && l.curve == "response");
    CHECK((l.crossovers == std::vector<std::string>{"x1", "x2", "x3"}));
    CHECK((l.prefixes == std::vector<std::string>{"b1", "b2", "b3", "b4"}));
    CHECK((l.gr_meters == std::vector<std::string>{"b1_gr", "b2_gr", "b3_gr", "b4_gr"}));
    CHECK(l.names.size() == 2);
    if (l.names.size() == 2) {
        CHECK(l.names[0].count == 3 &&
              (l.names[0].names == std::vector<std::string>{"LOW", "MID", "HIGH"}));
        CHECK(l.names[1].count == 4 &&
              (l.names[1].names == std::vector<std::string>{"LOW", "LOW-MID", "HIGH-MID", "HIGH"}));
    }
}

void plain_round_trip() {
    PluginInfo p = fake_band_plugin();
    p.layout = PluginBandLayout{};
    PluginCatalog back;
    std::string error;
    CHECK(round_trip(p, back, error));
    if (back.plugins.size() != 1) return;
    const PluginBandLayout& l = back.plugins[0].layout;
    CHECK(l.kind == 0 && l.count_param.empty() && l.crossovers.empty() && l.prefixes.empty() &&
          l.names.empty() && l.curve.empty());
}

void refusals() {
    PluginInfo p = fake_band_plugin();
    p.layout.kind = kLastLayoutKind + 1;
    CHECK(mentions(refusal(p), "a kind this version does not define"));
    CHECK(mentions(refusal(p), "Fake Multiband"));

    p = fake_band_plugin();
    p.layout.kind = uint32_t(PluginLayoutKind::None);
    CHECK(mentions(refusal(p), "fields under kind none"));

    p = fake_band_plugin();
    p.layout.crossovers[1] = "x9";
    CHECK(mentions(refusal(p), "crossover x9"));

    p = fake_band_plugin();
    p.layout.crossovers.pop_back();
    CHECK(mentions(refusal(p), "crossovers that do not match"));

    p = fake_band_plugin();
    p.layout.gr_meters[3] = "nope";
    CHECK(mentions(refusal(p), "band meter nope"));

    p = fake_band_plugin();
    p.layout.curve = "spectrum";
    CHECK(mentions(refusal(p), "band curve spectrum"));

    p = fake_band_plugin();
    p.layout.prefixes[2] = "b1";
    CHECK(mentions(refusal(p), "band prefix b1 twice"));

    p = fake_band_plugin();
    p.layout.count_base = 4;  // 4 .. 5 bands over 4
    CHECK(mentions(refusal(p), "band counts 4 .. 5"));

    p = fake_band_plugin();
    p.layout.count_param = "x1";  // continuous, not a choice
    CHECK(mentions(refusal(p), "not a choice"));

    p = fake_band_plugin();
    p.layout.names[0].names.pop_back();
    CHECK(mentions(refusal(p), "band names for 3 bands"));

    p = fake_band_plugin();
    p.layout.names[1].count = 3;
    p.layout.names[1].names.pop_back();
    CHECK(mentions(refusal(p), "repeated"));
}

}  // namespace

int main() {
    version();
    banded_round_trip();
    plain_round_trip();
    refusals();
    if (failures == 0) std::printf("band layout wire: ok\n");
    return failures == 0 ? 0 : 1;
}
