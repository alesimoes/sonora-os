// SPDX-License-Identifier: GPL-3.0-or-later
//
// What every read view shares (ai.agent_protocol §14.1, slice T2): the
// bounded page, the opaque ids of ADR-0337 ("trk:12", "bus:3", "ins:12/2"),
// and the helpers that copy chosen keys out of the staged session document.
// A read never returns the document whole: a 100-track session must not
// fill a model's context, so every list is paged and every page has a byte
// budget as well as a count.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

#include <sonora/json/json.h>

#include "tool_provider.h"

namespace sonora::agent::ssp::read {

inline constexpr std::size_t kDefaultLimit = 50;
inline constexpr std::size_t kMaxLimit = 200;
// A page stops early when its items pass this many bytes of JSON, so a
// page of heavy items (inserts with many parameters) stays readable.
inline constexpr std::size_t kPageBytes = 48 * 1024;

struct Page {
    std::size_t offset = 0;
    std::size_t limit = kDefaultLimit;
};

// "offset" and "limit" of the arguments; the schema already bounded them.
Page page_of(const json::Value& args, std::size_t default_limit = kDefaultLimit,
             std::size_t max_limit = kMaxLimit);

ToolResult ok(json::Value data);
// A refusal with the server's invalid-arguments word (a name that is not in
// the session is an argument error, the model can fix it).
ToolResult bad_argument(const std::string& message);

json::Value integer(std::int64_t n);
json::Value text(const std::string& s);

// "trk:12" from the document's numeric id; empty when `id` is not an integer.
std::string opaque(const char* prefix, const json::Value* id);
// The inverse: true when `s` is `prefix` plus decimal digits.
bool parse_opaque(const std::string& s, const char* prefix, std::int64_t& id);
std::int64_t number_of(const json::Value* v, std::int64_t fallback = 0);

// Members of `from` named in `keys`, in that order, copied when present.
void copy_keys(const json::Value& from, json::Value& to, std::initializer_list<const char*> keys);
const json::Value* array_of(const json::Value& doc, const char* key);

using Project = std::function<json::Value(const json::Value&)>;

// {"total", "offset", "next_offset" (null on the last page), "items"}: the
// items from page.offset on, each through `project`, stopping at the page's
// count or byte budget (always at least one item).
json::Value paged(const std::vector<const json::Value*>& items, const Page& page,
                  const Project& project);
std::vector<const json::Value*> pointers(const json::Value* array);

}  // namespace sonora::agent::ssp::read
