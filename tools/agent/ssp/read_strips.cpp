// SPDX-License-Identifier: GPL-3.0-or-later
#include "read_strips.h"

#include <algorithm>

#include "read_common.h"

namespace sonora::agent::ssp::read {
namespace {

void add_all(std::vector<Strip>& out, const json::Value& doc, const char* key, const char* prefix,
             const char* fixed_kind) {
    const json::Value* list = array_of(doc, key);
    if (!list) return;
    for (const json::Value& v : list->items()) {
        Strip s;
        s.id = opaque(prefix, v.find("id"));
        if (s.id.empty()) continue;
        s.owner = s.id.substr(std::char_traits<char>::length(prefix));
        const json::Value* kind = v.find("kind");
        s.kind = fixed_kind ? fixed_kind : (kind && kind->is_string() ? kind->text() : "audio");
        s.value = &v;
        out.push_back(std::move(s));
    }
}

}  // namespace

std::vector<Strip> strips_of(const json::Value& doc) {
    std::vector<Strip> out;
    add_all(out, doc, "tracks", "trk:", nullptr);
    add_all(out, doc, "buses", "bus:", "bus");
    add_all(out, doc, "vcas", "vca:", "vca");
    if (const json::Value* m = doc.find("monitor_bus"); m && m->is_object())
        out.push_back(Strip{"master", "master", "master", m});
    return out;
}

const Strip* find_strip(const std::vector<Strip>& strips, const std::string& id) {
    const auto it = std::find_if(strips.begin(), strips.end(),
                                 [&](const Strip& s) { return s.id == id; });
    return it == strips.end() ? nullptr : &*it;
}

json::Value insert_view(const Strip& owner, const json::Value& insert, std::size_t max_params) {
    json::Value out = json::Value::object();
    out.set("id", text("ins:" + owner.owner + "/" + std::to_string(number_of(insert.find("slot")))));
    copy_keys(insert, out, {"slot"});
    if (const json::Value* p = insert.find("plugin"); p && p->is_object()) {
        json::Value plugin = json::Value::object();
        copy_keys(*p, plugin, {"format", "id", "name", "version"});
        out.set("plugin", std::move(plugin));
    }
    copy_keys(insert, out, {"active", "bypass"});
    const json::Value* params = array_of(insert, "params");
    const std::size_t total = params ? params->items().size() : 0;
    out.set("param_count", integer(static_cast<std::int64_t>(total)));
    json::Value list = json::Value::array();
    for (std::size_t i = 0; params && i < total && i < max_params; ++i) list.push(params->items()[i]);
    out.set("params", std::move(list));
    out.set("params_truncated", json::Value::boolean(total > max_params));
    return out;
}

}  // namespace sonora::agent::ssp::read
