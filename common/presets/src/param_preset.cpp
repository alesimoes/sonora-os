// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/presets/param_preset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>

#include "sonora/json/json.h"

namespace sonora::presets {
namespace {

using json::Value;

bool fail(std::string& error, std::string why) {
    error = std::move(why);
    return false;
}

bool among(const std::string& key, std::initializer_list<const char*> names) {
    return std::any_of(names.begin(), names.end(), [&](const char* n) { return key == n; });
}

// The object's members are among `allowed` and `required` are all there.
bool keys_ok(const Value& v, std::initializer_list<const char*> required,
             std::initializer_list<const char*> optional, const std::string& where,
             std::string& error) {
    if (!v.is_object()) return fail(error, where + " is not an object");
    for (const auto& member : v.members()) {
        const std::string& key = member.first;
        if (!among(key, required) && !among(key, optional))
            return fail(error, where + " has an unknown key \"" + key + "\"");
    }
    for (const char* key : required)
        if (v.find(key) == nullptr) return fail(error, where + " has no \"" + key + "\"");
    return true;
}

bool read_name(const Value& v, const std::string& what, std::string& out, std::string& error) {
    if (!v.is_string()) return fail(error, what + " is not a string");
    const std::string why = preset_name_problem(v.text());
    if (!why.empty()) return fail(error, what + " " + why);
    out = v.text();
    return true;
}

bool read_params(const Value& v, const std::string& where, std::map<std::string, float>& out,
                 std::string& error) {
    if (!v.is_object()) return fail(error, where + ": params is not an object");
    if (v.members().size() > kMaxPresetValues) return fail(error, where + " holds too many values");
    for (const auto& [id, value] : v.members()) {
        float f = 0.0f;
        if (id.empty()) return fail(error, where + " has a value with no id");
        if (!value.is_number() || !value.to_float(f) || !std::isfinite(f))
            return fail(error, where + ": \"" + id + "\" is not a number");
        out[id] = f;
    }
    return true;
}

bool read_preset(const Value& v, std::size_t index, ParamPreset& out, std::string& error) {
    const std::string at = "preset " + std::to_string(index + 1);
    if (!keys_ok(v, {"name", "group", "params"}, {}, at, error)) return false;
    if (!read_name(*v.find("name"), at + ": the name", out.name, error)) return false;
    const std::string where = "\"" + out.name + "\"";
    return read_name(*v.find("group"), where + ": the group", out.group, error) &&
           read_params(*v.find("params"), where, out.params, error);
}

bool read_format(const Value& v, std::string& error) {
    if (!v.is_string()) return fail(error, "the format is not a string");
    if (v.text() == kParamPresetFormat) return true;
    if (v.text().rfind(kParamPresetFormatPrefix, 0) == 0)
        return fail(error, "made by another version of Sonora (" + v.text() + ")");
    return fail(error, "not a plug-in preset file");
}

bool read_keep(const Value* v, std::set<std::string>& out, std::string& error) {
    if (v == nullptr) return true;
    if (!v->is_array()) return fail(error, "keep is not a list");
    for (const Value& id : v->items()) {
        if (!id.is_string() || id.text().empty()) return fail(error, "keep holds something that is not an id");
        out.insert(id.text());
    }
    return true;
}

std::string repeated_name(const std::vector<ParamPreset>& presets) {
    std::set<std::string> seen;
    for (const ParamPreset& p : presets)
        if (!seen.insert(p.name).second) return p.name;
    return {};
}

}  // namespace

bool valid_native_name(std::string_view native) {
    return !native.empty() && native.size() <= 64 &&
           std::all_of(native.begin(), native.end(), [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
           });
}

std::string preset_name_problem(std::string_view name) {
    if (name.empty()) return "is empty";
    if (name.size() > kMaxParamPresetName)
        return "is longer than " + std::to_string(kMaxParamPresetName) + " bytes";
    if (name.front() == ' ' || name.back() == ' ') return "starts or ends with a space";
    if (std::any_of(name.begin(), name.end(), [](char c) {
            const auto u = static_cast<unsigned char>(c);
            return u < 0x20 || u == 0x7f;
        }))
        return "holds a control character";
    if (!json::valid_utf8(name)) return "is not UTF-8";
    return {};
}

bool never_in_a_preset(std::string_view param_id) {
    // "lv2_enabled" is what the LV2 bundle calls the bypass.
    static constexpr std::array<std::string_view, 6> kIds = {
        "bypass", "lv2_enabled", "quality", "external_sc", "listen", "learn"};
    return std::find(kIds.begin(), kIds.end(), param_id) != kIds.end();
}

bool parse_param_presets(std::string_view bytes, ParamPresetFile& out, std::string& error) {
    if (bytes.size() > kMaxParamPresetBytes) return fail(error, "the file is too large");
    Value doc;
    json::Error at;
    if (!json::parse(bytes, doc, at))
        return fail(error, "line " + std::to_string(at.line) + ": " + at.message);
    // The version before the keys: a newer file may hold keys we do not know,
    // and "newer" is the reason worth saying.
    const Value* format = doc.is_object() ? doc.find("format") : nullptr;
    if (format == nullptr) return fail(error, "not a plug-in preset file");
    if (!read_format(*format, error)) return false;
    if (!keys_ok(doc, {"format", "plugin", "presets"}, {"keep"}, "the file", error)) return false;

    ParamPresetFile file;
    const Value& plugin = *doc.find("plugin");
    if (!plugin.is_string() || !valid_native_name(plugin.text()))
        return fail(error, "\"plugin\" does not name one of our plug-ins");
    file.plugin = plugin.text();
    if (!read_keep(doc.find("keep"), file.keep, error)) return false;
    const Value& presets = *doc.find("presets");
    if (!presets.is_array()) return fail(error, "presets is not a list");
    if (presets.items().size() > kMaxParamPresets) return fail(error, "the file holds too many presets");
    for (std::size_t i = 0; i < presets.items().size(); ++i) {
        ParamPreset p;
        if (!read_preset(presets.items()[i], i, p, error)) return false;
        file.presets.push_back(std::move(p));
    }
    if (const std::string twice = repeated_name(file.presets); !twice.empty())
        return fail(error, "two presets are named \"" + twice + "\"");
    out = std::move(file);
    return true;
}

bool write_param_presets(const ParamPresetFile& file, std::string& out, std::string& error) {
    Value doc = Value::object();
    doc.set("format", Value::string(kParamPresetFormat));
    doc.set("plugin", Value::string(file.plugin));
    if (!file.keep.empty()) {
        Value keep = Value::array();
        for (const std::string& id : file.keep) keep.push(Value::string(id));
        doc.set("keep", std::move(keep));
    }
    Value presets = Value::array();
    for (const ParamPreset& p : file.presets) {
        Value params = Value::object();
        for (const auto& [id, value] : p.params) params.set(id, Value::number_float(value));
        Value one = Value::object();
        one.set("name", Value::string(p.name));
        one.set("group", Value::string(p.group));
        one.set("params", std::move(params));
        presets.push(std::move(one));
    }
    doc.set("presets", std::move(presets));
    std::string bytes;
    if (!json::write(doc, bytes, error)) return false;
    // Read back by the one reader: what this build would refuse to load is
    // never written.
    ParamPresetFile check;
    if (!parse_param_presets(bytes, check, error)) return false;
    out = std::move(bytes);
    return true;
}

}  // namespace sonora::presets
