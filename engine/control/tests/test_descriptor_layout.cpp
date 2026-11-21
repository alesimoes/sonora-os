// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "layout" hint of a Sonora bundle's descriptor.json (ADR-0308):
//   - a bands layout lands on the catalog entry as the fake's banded
//     plug-in declares it, and the entry passes the wire decoder;
//   - a descriptor without one parses as before: kind None, the other
//     hints unchanged;
//   - an unknown kind, a malformed layout, or one naming a parameter, meter
//     or curve the entry lacks costs the layout only: the call succeeds and
//     the meters, curves and parameter hints still apply.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"
#include "sonora/plugin_scanner.h"

using namespace sonora;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

const char* const kHead = R"({
  "id": "org.sonora.multiband", "name": "Fake Multiband",
  "params": [{"id": "x1", "name": "Crossover 1", "section": "Crossovers", "widget": "knob"}],
  "meters": [
    {"id": "b1_gr", "name": "B1", "unit": "dB", "kind": "other", "min": 0.0, "max": 24.0},
    {"id": "b2_gr", "name": "B2", "unit": "dB", "kind": "other", "min": 0.0, "max": 24.0},
    {"id": "b3_gr", "name": "B3", "unit": "dB", "kind": "other", "min": 0.0, "max": 24.0},
    {"id": "b4_gr", "name": "B4", "unit": "dB", "kind": "other", "min": 0.0, "max": 24.0}
  ],
  "curves": [
    {"id": "response", "name": "Response", "x_unit": "Hz", "y_unit": "dB", "points": 128,
     "x_log": true, "x_min": 20.0, "x_max": 20000.0, "y_min": -24.0, "y_max": 0.0}
  ])";

const char* const kBands = R"("layout": {"kind": "bands", "count_param": "bands",
  "count_base": 3, "crossovers": ["x1", "x2", "x3"], "prefix": ["b1", "b2", "b3", "b4"],
  "gr_meters": ["b1_gr", "b2_gr", "b3_gr", "b4_gr"],
  "names": {"3": ["LOW", "MID", "HIGH"], "4": ["LOW", "LOW-MID", "HIGH-MID", "HIGH"]},
  "curve": "response"})";

std::string descriptor(const std::string& layout) {
    return std::string(kHead) + (layout.empty() ? "" : ",\n  " + layout) + "\n}";
}

// The scan's entry: the parameters, none of the hints.
api::PluginInfo scanned() {
    api::PluginInfo p = api::testing::fake_band_plugin();
    p.layout = api::PluginBandLayout{};
    p.meters.clear();
    p.curves.clear();
    return p;
}

bool same_layout(const api::PluginBandLayout& a, const api::PluginBandLayout& b) {
    if (a.names.size() != b.names.size()) return false;
    for (std::size_t i = 0; i < a.names.size(); ++i)
        if (a.names[i].count != b.names[i].count || a.names[i].names != b.names[i].names) {
            return false;
        }
    return a.kind == b.kind && a.count_param == b.count_param && a.count_base == b.count_base &&
           a.crossovers == b.crossovers && a.prefixes == b.prefixes &&
           a.gr_meters == b.gr_meters && a.curve == b.curve;
}

bool decodes(const api::PluginInfo& p) {
    api::PluginCatalog c, back;
    c.plugins = {p};
    std::string bytes, error;
    return api::wire::encode(c, bytes, error) && api::wire::decode(bytes, back, error);
}

// The layout is lost, everything else applied.
bool only_layout_dropped(const std::string& layout) {
    api::PluginInfo p = scanned();
    p.layout.kind = uint32_t(api::PluginLayoutKind::Bands);  // a stale one is replaced
    return apply_descriptor_hints(p, descriptor(layout)) &&
           p.layout.kind == uint32_t(api::PluginLayoutKind::None) && p.layout.prefixes.empty() &&
           p.meters.size() == 4 && p.curves.size() == 1 && p.params[1].section == "Crossovers" &&
           decodes(p);
}

std::string with(const char* from, const char* to) {
    std::string s = kBands;
    s.replace(s.find(from), std::string(from).size(), to);
    return s;
}

}  // namespace

int main() {
    std::printf("descriptor layout hint\n");
    {
        api::PluginInfo p = scanned();
        const bool ok = apply_descriptor_hints(p, descriptor(kBands));
        check(ok && same_layout(p.layout, api::testing::fake_band_plugin().layout),
              "a bands layout lands as declared");
        check(decodes(p), "the entry it makes passes the wire decoder");
    }
    {
        api::PluginInfo p = scanned();
        const bool ok = apply_descriptor_hints(p, descriptor(""));
        check(ok && same_layout(p.layout, api::PluginBandLayout{}) && p.meters.size() == 4 &&
                  p.params[1].section == "Crossovers" && decodes(p),
              "no layout: kind None, the other hints as before");
    }
    check(only_layout_dropped(R"("layout": {"kind": "rings"})"), "an unknown kind is dropped");
    check(only_layout_dropped(R"("layout": "bands")"), "a layout that is not an object is dropped");
    check(only_layout_dropped(with(R"("prefix": ["b1")", R"("prefix": [1)")),
          "a prefix that is not text is dropped");
    check(only_layout_dropped(with(R"("4": [)", R"("four": [)")),
          "a names key that is not a count is dropped");
    check(only_layout_dropped(with(R"("x3"])", R"("x7"])")),
          "a crossover the entry lacks is dropped");
    check(only_layout_dropped(with(R"("b4_gr"])", R"("b9_gr"])")),
          "a meter it does not publish is dropped");
    check(only_layout_dropped(with(R"("curve": "response")", R"("curve": "spectrum")")),
          "a curve it does not publish is dropped");
    check(only_layout_dropped(with(R"("count_base": 3)", R"("count_base": 2.5)")),
          "a count base that is not a whole number is dropped");
    {
        // A descriptor the other hints refuse leaves the entry as scanned.
        api::PluginInfo p = scanned();
        const std::string bad = std::string(R"({"meters": 3, )") + kBands + "}";
        check(!apply_descriptor_hints(p, bad) && p.layout.kind == 0, "refused hints touch nothing");
    }
    if (failures != 0) std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
