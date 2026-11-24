// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim layout and the file slots of a Sonora bundle's descriptor.json
// (ADR-0345), as the native SDK writes them (state.cpp, trim_layout_json
// and "files"):
//   - a "trim" layout lands as the fake trim plug-in declares it, and the
//     entry passes the wire decoder;
//   - a trim layout missing a required key, with bars out of range, or
//     naming a curve the entry lacks costs the layout only;
//   - "files" becomes the slots plugin.file.get shows, extensions split on
//     ','; a malformed list costs the slots only, never the entry.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/api/plugin_files.h"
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
  "id": "urn:sonora:fake:trim", "name": "Fake Trim",
  "meters": [
    {"id": "in", "name": "In", "unit": "dB", "kind": "other", "min": -60.0, "max": 0.0},
    {"id": "out", "name": "Out", "unit": "dB", "kind": "other", "min": -60.0, "max": 0.0},
    {"id": "sat", "name": "Saturation", "unit": "", "kind": "other", "min": 0.0, "max": 1.0},
    {"id": "trim_rms", "name": "Trim RMS", "unit": "dB", "kind": "other", "min": 0.0, "max": 12.0}
  ],
  "curves": [
    {"id": "applied", "name": "Applied", "x_unit": "Hz", "y_unit": "dB", "points": 24,
     "x_log": true, "x_min": 20.0, "x_max": 20000.0, "y_min": -12.0, "y_max": 12.0},
    {"id": "excess", "name": "Excess", "x_unit": "Hz", "y_unit": "dB", "points": 24,
     "x_log": true, "x_min": 20.0, "x_max": 20000.0, "y_min": 0.0, "y_max": 12.0}
  ])";

const char* const kTrim = R"("layout": {"kind": "trim", "depth": "depth", "range": "range",
  "low": "low", "high": "high", "applied_curve": "applied", "excess_curve": "excess",
  "sat_meter": "sat", "rms_meter": "trim_rms", "bars": 24, "target_slot": "target"})";

const char* const kFiles = R"("files": [{"id": "target", "name": "Target curve", "extensions": "json"}])";

std::string descriptor(const std::string& a, const std::string& b = "") {
    std::string s = kHead;
    for (const std::string& part : {a, b})
        if (!part.empty()) s += ",\n  " + part;
    return s + "\n}";
}

// The scan's entry: the parameters, none of the hints.
api::PluginInfo scanned() {
    api::PluginInfo p = api::testing::fake_trim_plugin();
    p.layout = api::PluginBandLayout{};
    p.meters.clear();
    p.curves.clear();
    return p;
}

bool same_trim(const api::PluginTrimLayout& a, const api::PluginTrimLayout& b) {
    return a.depth_param == b.depth_param && a.range_param == b.range_param && a.low_param == b.low_param &&
           a.high_param == b.high_param && a.ceiling_param == b.ceiling_param &&
           a.applied_curve == b.applied_curve && a.excess_curve == b.excess_curve &&
           a.sat_meter == b.sat_meter && a.rms_meter == b.rms_meter && a.bars == b.bars &&
           a.target_slot == b.target_slot;
}

bool decodes(const api::PluginInfo& p) {
    api::PluginCatalog c, back;
    c.plugins = {p};
    std::string bytes, error;
    return api::wire::encode(c, bytes, error) && api::wire::decode(bytes, back, error);
}

std::string trim_with(const char* from, const char* to) {
    std::string s = kTrim;
    s.replace(s.find(from), std::string(from).size(), to);
    return s;
}

// The layout is lost, the meters and curves applied.
bool only_layout_dropped(const std::string& layout) {
    api::PluginInfo p = scanned();
    return apply_descriptor_hints(p, descriptor(layout)) &&
           p.layout.kind == uint32_t(api::PluginLayoutKind::None) && p.layout.trim.empty() &&
           p.meters.size() == 4 && p.curves.size() == 2 && decodes(p);
}

// The slots are lost, the entry kept whole.
bool only_files_dropped(const std::string& files) {
    api::PluginInfo p = scanned();
    std::vector<api::PluginFileSlotInfo> slots = {{"stale", "Stale", {}, ""}};
    return apply_descriptor_hints(p, descriptor(kTrim, files), &slots) && slots.empty() &&
           p.layout.kind == uint32_t(api::PluginLayoutKind::BandTrim) && p.meters.size() == 4;
}

}  // namespace

int main() {
    std::printf("descriptor trim layout\n");
    {
        api::PluginInfo p = scanned();
        const bool ok = apply_descriptor_hints(p, descriptor(kTrim));
        check(ok && p.layout.kind == uint32_t(api::PluginLayoutKind::BandTrim) &&
                  same_trim(p.layout.trim, api::testing::fake_trim_plugin().layout.trim),
              "a trim layout lands as declared");
        check(decodes(p), "the entry it makes passes the wire decoder");
    }
    {
        api::PluginInfo p = scanned();
        const bool ok = apply_descriptor_hints(p, descriptor(trim_with(R"("bars": 24)", R"("bars": 24, "ceiling": "range")")));
        check(ok && p.layout.trim.ceiling_param == "range" && decodes(p), "the optional ceiling is kept");
    }
    check(only_layout_dropped(trim_with(R"("depth": "depth", )", "")), "a missing depth drops the layout");
    check(only_layout_dropped(trim_with(R"("target_slot": "target")", R"("target_slot": "")")),
          "an empty target slot drops the layout");
    check(only_layout_dropped(trim_with(R"("bars": 24)", R"("bars": 0)")), "zero bars drop the layout");
    check(only_layout_dropped(trim_with(R"("bars": 24)", R"("bars": 33)")), "33 bars drop the layout");
    check(only_layout_dropped(trim_with(R"("excess_curve": "excess")", R"("excess_curve": "gone")")),
          "a curve the entry lacks drops the layout");
    check(only_layout_dropped(trim_with(R"("sat_meter": "sat")", R"("sat_meter": 3)")),
          "a meter id that is not text drops the layout");

    std::printf("descriptor file slots\n");
    {
        api::PluginInfo p = scanned();
        std::vector<api::PluginFileSlotInfo> slots;
        const bool ok = apply_descriptor_hints(p, descriptor(kTrim, kFiles), &slots);
        check(ok && slots == api::testing::fake_trim_insert_files(1).files,
              "\"files\" becomes the fake trim's slot: target, .json, at its default");
    }
    {
        api::PluginInfo p = scanned();
        std::vector<api::PluginFileSlotInfo> slots;
        const bool ok = apply_descriptor_hints(
            p, descriptor(R"("files": [{"id": "ir", "name": "Impulse", "extensions": "wav,flac"}])"), &slots);
        check(ok && slots.size() == 1 && slots[0].extensions == std::vector<std::string>({"wav", "flac"}),
              "extensions are split on ','");
    }
    {
        api::PluginInfo p = scanned();
        std::vector<api::PluginFileSlotInfo> slots = {{"stale", "Stale", {}, ""}};
        check(apply_descriptor_hints(p, descriptor(kTrim), &slots) && slots.empty(), "no \"files\": no slots");
    }
    check(only_files_dropped(R"("files": {"id": "target"})"), "a files list that is not a list is dropped");
    check(only_files_dropped(R"("files": [{"name": "Target curve", "extensions": "json"}])"),
          "a slot without an id is dropped");
    check(only_files_dropped(
              R"("files": [{"id": "t", "name": "A", "extensions": "json"}, {"id": "t", "name": "B", "extensions": "json"}])"),
          "a slot id twice drops the slots");
    check(only_files_dropped(R"("files": [{"id": "target", "name": "Target", "extensions": "JSON"}])"),
          "an upper-case extension drops the slots");

    std::printf(failures ? "descriptor_trim: %d FAILED\n" : "descriptor_trim: all passed\n", failures);
    return failures ? 1 : 0;
}
