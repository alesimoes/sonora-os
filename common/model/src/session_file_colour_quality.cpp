// SPDX-License-Identifier: GPL-3.0-or-later
//
// v33 -> v34 (ADR-0011 Amendment 5): the colour processors open at 4x. A
// session keeps only the values the operator moved, and the engine fills the
// rest from the plugin's defaults, so a Quality never touched would change
// with the default: the sound and the latency of a saved mix. Every such
// insert of an older file gets "off", what it was running, written into its
// values. From version 34 an absent Quality means the new default.
#include <cstddef>
#include <string>

#include "colour_quality_ids.h"
#include "session_migrations.h"

namespace sonora::model::detail {

namespace {

using json::Value;

// The value that keeps this insert at off: false when it is not one of the
// colour processors. A shape the reader will refuse is left for it to refuse.
bool pinned_value(const Value& insert, std::string& key, float& value) {
    const Value* plugin = insert.find("plugin");
    if (plugin == nullptr || !plugin->is_object()) return false;
    const Value* format = plugin->find("format");
    const Value* id = plugin->find("id");
    if (format == nullptr || !format->is_string() || id == nullptr || !id->is_string()) return false;
    for (const colour_quality::Processor& p : colour_quality::kProcessors) {
        if (format->text() == "lv2" && (id->text() == p.lv2 || id->text() == p.lv2_mono)) {
            key = colour_quality::kLv2Key;
            value = colour_quality::kLv2Off;
            return true;
        }
        if (format->text() == "vst3" && (id->text() == p.vst3 || id->text() == p.vst3_mono)) {
            key = std::to_string(p.vst3_param);
            value = colour_quality::kVst3Off;
            return true;
        }
    }
    return false;
}

bool mentions_key(const Value& params, const std::string& key) {
    for (const Value& e : params.items()) {
        const Value* k = e.is_object() ? e.find("key") : nullptr;
        if (k != nullptr && k->is_string() && k->text() == key) return true;
    }
    return false;
}

// The "inserts" of one strip: a track, an aux bus or the monitor bus.
void pin_strip(Value& strip) {
    if (!strip.is_object()) return;
    Value* inserts = strip.find("inserts");
    if (inserts == nullptr || !inserts->is_array()) return;
    for (std::size_t i = 0; i < inserts->items().size(); ++i) {
        Value& insert = inserts->items()[i];
        std::string key;
        float value = 0.0f;
        if (!insert.is_object() || !pinned_value(insert, key, value)) continue;
        Value* params = insert.find("params");
        if (params == nullptr || !params->is_array() || mentions_key(*params, key)) continue;
        Value& e = params->push(Value::object());
        e.set("key", Value::string(key));
        e.set("value", Value::number_float(value));
    }
}

void pin_list(Value& root, const char* name) {
    Value* list = root.find(name);
    if (list == nullptr || !list->is_array()) return;
    for (std::size_t i = 0; i < list->items().size(); ++i) pin_strip(list->items()[i]);
}

}  // namespace

// No Repair: nothing the operator sees or hears changes.
bool v33_to_v34(Value& root, std::vector<Repair>&, std::string&) {
    pin_list(root, "tracks");
    pin_list(root, "buses");
    if (Value* master = root.find("monitor_bus")) pin_strip(*master);
    return true;
}

}  // namespace sonora::model::detail
