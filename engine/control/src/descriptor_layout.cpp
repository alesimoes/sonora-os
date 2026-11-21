// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "layout" object of a descriptor.json (ADR-0308):
//   {"kind": "bands", "count_param": "bands", "count_base": 3,
//    "crossovers": ["x1", "x2", "x3"], "prefix": ["b1", "b2", "b3", "b4"],
//    "gr_meters": ["b1_gr", ...], "names": {"3": ["LOW", "MID", "HIGH"], ...},
//    "curve": "response"}
#include "descriptor_layout.h"

#include <cstdint>
#include <string>
#include <vector>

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

}  // namespace

api::PluginBandLayout parse_layout_hint(const json::Value* v) {
    api::PluginBandLayout l;
    const json::Value* kind = (v != nullptr && v->is_object()) ? v->find("kind") : nullptr;
    if (kind == nullptr || !kind->is_string() || kind->text() != "bands") return l;
    l.kind = uint32_t(api::PluginLayoutKind::Bands);
    if (!parse_bands(*v, l)) l = api::PluginBandLayout{};
    return l;
}

}  // namespace sonora
