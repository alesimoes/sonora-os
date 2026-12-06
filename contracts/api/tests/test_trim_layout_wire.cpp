// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim panel layout on the wire (ADR-0345, protocol 113):
//   - the fake's trim plug-in round-trips with every trim field;
//   - Bands and None entries carry an empty trim, and the banded fake still
//     round-trips;
//   - each inconsistency trim_layout_problem() names is refused by the
//     decoder, in words naming the plug-in, and fields of one kind under
//     another are refused.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"

using namespace sonora::api;
using sonora::api::testing::fake_band_plugin;
using sonora::api::testing::fake_trim_plugin;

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

void version() {
    CHECK(kProtocolVersion == 120);
    CHECK(kLastLayoutKind == 2 && uint32_t(PluginLayoutKind::BandTrim) == 2);
}

void trim_round_trip() {
    PluginInfo p = fake_trim_plugin();
    p.params.push_back(p.params[1]);
    p.params.back().index = uint32_t(p.params.size() - 1);
    p.params.back().key = "ceiling";
    p.layout.trim.ceiling_param = "ceiling";
    CHECK(band_layout_problem(p).empty());
    PluginCatalog back;
    std::string error;
    CHECK(round_trip(p, back, error));
    CHECK(back.plugins.size() == 1);
    if (back.plugins.size() != 1) return;
    const PluginBandLayout& l = back.plugins[0].layout;
    CHECK(l.kind == uint32_t(PluginLayoutKind::BandTrim));
    CHECK(l.count_param.empty() && l.prefixes.empty() && l.curve.empty());
    const PluginTrimLayout& t = l.trim;
    CHECK(t.depth_param == "depth" && t.range_param == "range" && t.low_param == "low" &&
          t.high_param == "high" && t.ceiling_param == "ceiling");
    CHECK(t.applied_curve == "applied" && t.excess_curve == "excess");
    CHECK(t.sat_meter == "sat" && t.rms_meter == "trim_rms");
    CHECK(t.bars == 24 && t.target_slot == "target");
}

void other_kinds_carry_no_trim() {
    PluginCatalog back;
    std::string error;
    CHECK(round_trip(fake_band_plugin(), back, error) && back.plugins.size() == 1 &&
          back.plugins[0].layout.trim.empty());
    PluginInfo plain = fake_trim_plugin();
    plain.layout = PluginBandLayout{};
    CHECK(round_trip(plain, back, error) && back.plugins[0].layout.kind == 0 &&
          back.plugins[0].layout.trim.empty());
}

void refusals() {
    PluginInfo p = fake_trim_plugin();
    p.layout.trim.depth_param = "";
    CHECK(mentions(refusal(p), "Fake Trim has a layout with no depth parameter"));
    p = fake_trim_plugin();
    p.layout.trim.high_param = "top";
    CHECK(mentions(refusal(p), "a high parameter top it does not have"));
    p = fake_trim_plugin();
    p.layout.trim.ceiling_param = "ceiling";
    CHECK(mentions(refusal(p), "a ceiling parameter ceiling"));
    p = fake_trim_plugin();
    p.layout.trim.excess_curve = "found";
    CHECK(mentions(refusal(p), "an excess curve found it does not publish"));
    p = fake_trim_plugin();
    p.layout.trim.sat_meter = "";
    CHECK(refusal(p).empty());  // optional (ADR-0356): the host derives it from the applied curve
    p.layout.trim.sat_meter = "nosuch";
    CHECK(mentions(refusal(p), "a saturation meter nosuch it does not publish"));
    p = fake_trim_plugin();
    p.layout.trim.rms_meter = "";
    CHECK(mentions(refusal(p), "no trim RMS meter"));
    p = fake_trim_plugin();
    p.layout.trim.bars = 0;
    CHECK(mentions(refusal(p), "0 trim bars"));
    p.layout.trim.bars = kMaxTrimBars + 1;
    CHECK(mentions(refusal(p), "33 trim bars"));
    p = fake_trim_plugin();
    p.layout.trim.target_slot = "";
    CHECK(mentions(refusal(p), "target slot"));
    p = fake_trim_plugin();
    p.layout.curve = "applied";
    CHECK(mentions(refusal(p), "band fields under kind band trim"));
    p = fake_trim_plugin();
    p.layout.kind = uint32_t(PluginLayoutKind::None);
    CHECK(mentions(refusal(p), "fields under kind none"));
    PluginInfo b = fake_band_plugin();
    b.layout.trim.bars = 4;
    CHECK(mentions(refusal(b), "trim fields under kind bands"));
    p = fake_trim_plugin();
    p.layout.kind = kLastLayoutKind + 1;
    CHECK(mentions(refusal(p), "a kind this version does not define"));
}

}  // namespace

int main() {
    version();
    trim_round_trip();
    other_kinds_carry_no_trim();
    refusals();
    if (failures == 0) std::printf("trim layout wire: ok\n");
    return failures == 0 ? 0 : 1;
}
