// SPDX-License-Identifier: GPL-3.0-or-later
#include "read_provider.h"

#include <cstring>
#include <string>
#include <utility>

#include "read_common.h"
#include "read_views.h"
#include "refusal.h"

namespace sonora::agent::ssp {
namespace {

struct ReadTool {
    const char* id;
    ToolResult (*view)(const json::Value& doc, const json::Value& args);
};

ToolResult info_view(const json::Value& d, const json::Value&) { return read::session_info(d); }
ToolResult transport_view(const json::Value& d, const json::Value&) {
    return read::transport_read(d);
}

const ReadTool kTools[] = {
    {"session.info", info_view},          {"session.read", read::session_overview},
    {"tracks.list", read::tracks_list},   {"track.get", read::track_get},
    {"regions.list", read::regions_list}, {"groups.list", read::groups_list},
    {"sources.list", read::sources_list},
    {"mixer.read", read::mixer_read},     {"insert.get", read::insert_get},
    {"automation.read", read::automation_read},
    {"transport.read", transport_view},   {"timeline.read", read::timeline_read},
};

struct ReadResource {
    const char* uri;
    const char* name;
    const char* tool;
    const char* description;
    bool paged = true;
};

// Each is the tool of the same name with no other argument than the page.
const ReadResource kResources[] = {
    {"ssp://session", "session", "session.read", "Session info and the strip index (first page)"},
    {"ssp://tracks", "tracks", "tracks.list", "Tracks: kind, inputs, mono or stereo, folders, groups (first page)"},
    {"ssp://mixer", "mixer", "mixer.read", "Faders, pans, sends, buses and inserts (first page)"},
    {"ssp://groups", "groups", "groups.list", "Groups, VCAs and folders (first page)"},
    {"ssp://sources", "sources", "sources.list", "The audio files the regions play (first page)"},
    {"ssp://transport", "transport", "transport.read", "Saved transport settings", false},
    {"ssp://timeline", "timeline", "timeline.read", "Tempo map and markers (first page)"},
};

class NoCancel final : public CallContext {
public:
    bool cancelled() const override { return false; }
};

const ReadTool* find_tool(const std::string& id) {
    for (const ReadTool& t : kTools)
        if (id == t.id) return &t;
    return nullptr;
}

// The page a resource address names: "?offset=50&limit=20", either alone.
// Anything else is refused, so a mistyped page is not read as the first one.
bool page_args(const std::string& query, json::Value& args, std::string& error) {
    std::size_t at = 0;
    while (at < query.size()) {
        std::size_t end = query.find('&', at);
        if (end == std::string::npos) end = query.size();
        const std::string item = query.substr(at, end - at);
        at = end + 1;
        const std::size_t eq = item.find('=');
        const std::string key = item.substr(0, eq);
        const std::string digits = eq == std::string::npos ? std::string() : item.substr(eq + 1);
        if ((key != "offset" && key != "limit") || digits.empty() || digits.size() > 7 ||
            digits.find_first_not_of("0123456789") != std::string::npos ||
            args.find(key.c_str()) != nullptr) {
            error = "a page is ?offset=N&limit=N, not \"" + item + "\"";
            return false;
        }
        args.set(key, json::Value::integer(std::stoll(digits)));
    }
    return true;
}

}  // namespace

bool AgentSessionSource::fetch(json::Value& doc, ToolResult& refusal) {
    std::string bytes;
    if (!session_.read(bytes, refusal)) return false;
    json::Error error;
    if (json::parse(bytes, doc, error)) return true;
    refusal = read::bad_argument("the engine's session copy does not parse: " + error.message);
    refusal.word = api::kAgentPolicy;
    return false;
}

std::vector<ToolSpec> ReadProvider::tools() const {
    std::vector<ToolSpec> out;
    for (const ReadTool& t : kTools)
        if (const ToolSpec* spec = catalog_.find(t.id)) out.push_back(*spec);
    return out;
}

std::vector<ResourceSpec> ReadProvider::resources() const {
    std::vector<ResourceSpec> out;
    for (const ReadResource& r : kResources)
        if (catalog_.find(r.tool))
            out.push_back(ResourceSpec{r.uri, r.name, r.description, "application/json", r.paged});
    return out;
}

ToolResult ReadProvider::call(const std::string& tool, const json::Value& args,
                              const CallContext&) {
    const ReadTool* t = find_tool(tool);
    if (!t) return read::bad_argument(tool + " is not a read tool");
    json::Value doc;
    ToolResult refusal;
    if (!source_.fetch(doc, refusal)) return refusal;
    return t->view(doc, args);
}

bool ReadProvider::read(const std::string& uri, json::Value& out, std::string& error) {
    const std::size_t mark = uri.find('?');
    const std::string address = uri.substr(0, mark);
    for (const ReadResource& r : kResources) {
        if (address != r.uri) continue;
        json::Value args = json::Value::object();
        if (mark != std::string::npos) {
            if (!r.paged) {
                error = address + " has no pages";
                return false;
            }
            if (!page_args(uri.substr(mark + 1), args, error)) return false;
        }
        const ToolResult result = call(r.tool, args, NoCancel());
        if (result.is_error) {
            error = result.message;
            return false;
        }
        out = result.data;
        return true;
    }
    error = "unknown resource";
    return false;
}

}  // namespace sonora::agent::ssp
