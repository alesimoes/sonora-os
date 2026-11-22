// SPDX-License-Identifier: GPL-3.0-or-later
#include "read_provider.h"

#include <cstring>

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
    {"mixer.read", read::mixer_read},     {"insert.get", read::insert_get},
    {"automation.read", read::automation_read},
    {"transport.read", transport_view},   {"timeline.read", read::timeline_read},
};

struct ReadResource {
    const char* uri;
    const char* name;
    const char* tool;
    const char* description;
};

// The first page of the tool of the same name; a client pages with the tool.
const ReadResource kResources[] = {
    {"ssp://session", "session", "session.read", "Session info and the strip index (first page)"},
    {"ssp://tracks", "tracks", "tracks.list", "Tracks: kind, inputs, mono or stereo, folders, groups (first page)"},
    {"ssp://mixer", "mixer", "mixer.read", "Faders, pans, sends, buses and inserts (first page)"},
    {"ssp://groups", "groups", "groups.list", "Groups, VCAs and folders (first page)"},
    {"ssp://transport", "transport", "transport.read", "Saved transport settings"},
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
        if (catalog_.find(r.tool)) out.push_back(ResourceSpec{r.uri, r.name, r.description});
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
    for (const ReadResource& r : kResources) {
        if (uri != r.uri) continue;
        const ToolResult result = call(r.tool, json::Value::object(), NoCancel());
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
