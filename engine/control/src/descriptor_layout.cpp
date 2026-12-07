// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "layout" object of a descriptor.json (ADR-0308):
//   {"kind": "bands", "count_param": "bands", "count_base": 3,
//    "crossovers": ["x1", "x2", "x3"], "prefix": ["b1", "b2", "b3", "b4"],
//    "gr_meters": ["b1_gr", ...], "names": {"3": ["LOW", "MID", "HIGH"], ...},
//    "curve": "response"}
// or, for a trim panel (ADR-0345, the native SDK's trim_layout_json):
//   {"kind": "trim", "depth": "depth", "range": "range", "low": "low",
//    "high": "high", "ceiling": "...", "applied_curve": "applied",
//    "excess_curve": "excess", "sat_meter": "sat" (optional), "rms_meter": "trim_rms",
//    "bars": 24, "target_slot": "target"}
#include "descriptor_layout.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/plugin_trim_layout.h"
#include "sonora/api/wire.h"

namespace sonora {

namespace {

bool text_list(const json::Value* v, std::vector<std::string>& out) {
    if (v == nullptr) return true;  // every list is optional; the cross-check sizes them
    if (!v->is_array() || v->items().size() > api::kMaxLayoutBands) return false;
    for (const json::Value& each : v->items()) {
        if (!each.is_string() || each.text().size() > api::wire::kMaxParamKeyBytes) return false;
        out.push_back(each.text());
    }
    return true;
}

bool optional_text(const json::Value* v, std::string& out) {
    if (v == nullptr) return true;
    if (!v->is_string() || v->text().size() > api::wire::kMaxParamKeyBytes) return false;
    out = v->text();
    return true;
}

bool band_count_key(const std::string& key, uint32_t& out) {
    if (key.empty() || key.size() > 2) return false;
    out = 0;
    for (char c : key) {
        if (c < '0' || c > '9') return false;
        out = out * 10 + uint32_t(c - '0');
    }
    return true;
}

bool band_names(const json::Value* v, std::vector<api::PluginBandNames>& out) {
    if (v == nullptr) return true;
    if (!v->is_object() || v->members().size() > api::kMaxLayoutBands) return false;
    for (const auto& member : v->members()) {
        api::PluginBandNames n;
        if (!band_count_key(member.first, n.count) || !text_list(&member.second, n.names)) {
            return false;
        }
        out.push_back(std::move(n));
    }
    return true;
}

bool parse_bands(const json::Value& o, api::PluginBandLayout& l) {
    const json::Value* base = o.find("count_base");
    std::int64_t b = 0;
    if (base != nullptr && (!base->to_int64(b) || b < 0 || b > int64_t(api::kMaxLayoutBands))) {
        return false;
    }
    l.count_base = uint32_t(b);
    return optional_text(o.find("count_param"), l.count_param) &&
           text_list(o.find("crossovers"), l.crossovers) &&
           text_list(o.find("prefix"), l.prefixes) && text_list(o.find("gr_meters"), l.gr_meters) &&
           band_names(o.find("names"), l.names) && optional_text(o.find("curve"), l.curve);
}

// Every field but the ceiling and the saturation meter is required (the
// host derives the saturation from the applied curve when it is absent,
// ADR-0356); trim_layout_problem() then checks
// each against the entry.
bool parse_trim(const json::Value& o, api::PluginTrimLayout& t) {
    const auto required = [&o](const char* key, std::string& out) {
        return o.find(key) != nullptr && optional_text(o.find(key), out) && !out.empty();
    };
    const json::Value* bars = o.find("bars");
    std::int64_t n = 0;
    if (bars == nullptr || !bars->to_int64(n) || n < 1 || n > int64_t(api::kMaxTrimBars)) return false;
    t.bars = uint32_t(n);
    return required("depth", t.depth_param) && required("range", t.range_param) &&
           required("low", t.low_param) && required("high", t.high_param) &&
           optional_text(o.find("ceiling"), t.ceiling_param) &&
           required("applied_curve", t.applied_curve) && required("excess_curve", t.excess_curve) &&
           optional_text(o.find("sat_meter"), t.sat_meter) && required("rms_meter", t.rms_meter) &&
           required("target_slot", t.target_slot);
}

}  // namespace

api::PluginBandLayout parse_layout_hint(const json::Value* v) {
    api::PluginBandLayout l;
    const json::Value* kind = (v != nullptr && v->is_object()) ? v->find("kind") : nullptr;
    if (kind == nullptr || !kind->is_string()) return l;
    if (kind->text() == "bands") {
        l.kind = uint32_t(api::PluginLayoutKind::Bands);
        if (!parse_bands(*v, l)) l = api::PluginBandLayout{};
    } else if (kind->text() == "trim") {
        l.kind = uint32_t(api::PluginLayoutKind::BandTrim);
        if (!parse_trim(*v, l.trim)) l = api::PluginBandLayout{};
    }
    return l;
}

std::vector<api::PluginFileSlotInfo> parse_file_slots(const json::Value* v) {
    std::vector<api::PluginFileSlotInfo> out;
    if (v == nullptr || !v->is_array() || v->items().size() > api::kMaxFileSlots) return out;
    for (const json::Value& o : v->items()) {
        const json::Value* id = o.is_object() ? o.find("id") : nullptr;
        const json::Value* name = o.is_object() ? o.find("name") : nullptr;
        const json::Value* ext = o.is_object() ? o.find("extensions") : nullptr;
        if (id == nullptr || name == nullptr || !id->is_string() || !name->is_string() ||
            (ext != nullptr && !ext->is_string()))
            return {};
        api::PluginFileSlotInfo slot;
        slot.id = id->text();
        slot.name = name->text();
        const std::string list = ext != nullptr ? ext->text() : std::string();
        for (std::size_t at = 0; at < list.size();) {
            const std::size_t comma = std::min(list.find(',', at), list.size());
            if (comma > at) slot.extensions.push_back(list.substr(at, comma - at));
            at = comma + 1;
        }
        out.push_back(std::move(slot));
    }
    api::InsertInfo probe;
    probe.insert = 1;
    probe.files = out;
    if (!api::validate_insert_info(probe).empty()) out.clear();
    return out;
}

}  // namespace sonora
