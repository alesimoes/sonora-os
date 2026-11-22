// SPDX-License-Identifier: GPL-3.0-or-later
#include "read_common.h"

#include <algorithm>
#include <charconv>
#include <utility>

#include "refusal.h"

namespace sonora::agent::ssp::read {

Page page_of(const json::Value& args, std::size_t default_limit, std::size_t max_limit) {
    Page p;
    p.limit = default_limit;
    std::int64_t n = 0;
    if (const json::Value* v = args.find("offset"); v && v->to_int64(n) && n > 0)
        p.offset = static_cast<std::size_t>(n);
    if (const json::Value* v = args.find("limit"); v && v->to_int64(n) && n > 0)
        p.limit = std::min(static_cast<std::size_t>(n), max_limit);
    return p;
}

ToolResult ok(json::Value data) {
    ToolResult r;
    r.data = std::move(data);
    return r;
}

ToolResult bad_argument(const std::string& message) {
    ToolResult r;
    r.is_error = true;
    r.word = kWordInvalidArguments;
    r.message = message;
    return r;
}

json::Value integer(std::int64_t n) { return json::Value::integer(n); }
json::Value text(const std::string& s) { return json::Value::string(s); }

std::string opaque(const char* prefix, const json::Value* id) {
    std::int64_t n = 0;
    if (!id || !id->is_number() || !id->to_int64(n)) return std::string();
    return prefix + std::to_string(n);
}

bool parse_opaque(const std::string& s, const char* prefix, std::int64_t& id) {
    const std::string p = prefix;
    if (s.size() <= p.size() || s.compare(0, p.size(), p) != 0) return false;
    const char* first = s.data() + p.size();
    const char* last = s.data() + s.size();
    const auto r = std::from_chars(first, last, id);
    return r.ec == std::errc() && r.ptr == last;
}

std::int64_t number_of(const json::Value* v, std::int64_t fallback) {
    std::int64_t n = 0;
    return v && v->is_number() && v->to_int64(n) ? n : fallback;
}

void copy_keys(const json::Value& from, json::Value& to, std::initializer_list<const char*> keys) {
    for (const char* k : keys)
        if (const json::Value* v = from.find(k)) to.set(k, *v);
}

const json::Value* array_of(const json::Value& doc, const char* key) {
    const json::Value* v = doc.find(key);
    return v && v->is_array() ? v : nullptr;
}

std::vector<const json::Value*> pointers(const json::Value* array) {
    std::vector<const json::Value*> out;
    if (!array) return out;
    out.reserve(array->items().size());
    for (const json::Value& v : array->items()) out.push_back(&v);
    return out;
}

json::Value paged(const std::vector<const json::Value*>& items, const Page& page,
                  const Project& project) {
    json::Value out = json::Value::object();
    json::Value list = json::Value::array();
    const std::size_t first = std::min(page.offset, items.size());
    std::size_t at = first;
    std::size_t bytes = 0;
    std::size_t count = 0;
    for (; at < items.size() && count < page.limit; ++at) {
        json::Value item = project(*items[at]);
        std::string encoded, why;
        const std::size_t size = json::write(item, encoded, why) ? encoded.size() : 0;
        if (count > 0 && bytes + size > kPageBytes) break;
        bytes += size;
        list.push(std::move(item));
        ++count;
    }
    out.set("total", integer(static_cast<std::int64_t>(items.size())));
    out.set("offset", integer(static_cast<std::int64_t>(first)));
    out.set("next_offset", at < items.size() ? integer(static_cast<std::int64_t>(at))
                                              : json::Value::null());
    out.set("items", std::move(list));
    return out;
}

}  // namespace sonora::agent::ssp::read
