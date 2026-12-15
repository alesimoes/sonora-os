// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/agent_import_file.h"

#include <utility>

#include "agent_text.h"

namespace sonora::api {

using namespace agent_text;

std::string encode_agent_import_file(const AgentImportFile& v) {
    Fields f{{"path", v.path}};
    if (v.track != 0) f.emplace_back("track", std::to_string(v.track));
    if (v.at != 0) f.emplace_back("at", std::to_string(v.at));
    if (!v.name.empty()) f.emplace_back("name", v.name);
    return join(f);
}

bool decode_agent_import_file(const std::string& text, AgentImportFile& out, std::string& why) {
    AgentImportFile v;
    if (text.find('\t') == std::string::npos && text.find('\n') == std::string::npos) {
        v.path = text;
    } else {
        Fields f;
        if (!split(text, f, why)) return false;
        Keys k(f, why);
        if (!k.only({"path", "track", "at", "name"}) || !k.one("path", v.path, 4096)) return false;
        const bool has_track = !k.all("track").empty();
        const bool has_at = !k.all("at").empty();
        const bool has_name = !k.all("name").empty();
        if ((has_track && !k.u64("track", v.track)) || (has_at && !k.u64("at", v.at)) ||
            (has_name && !k.one("name", v.name, 256))) {
            return false;
        }
    }
    if (v.path.empty() || v.path[0] != '/') {
        why = "agent: source.import_file needs an absolute path";
        return false;
    }
    out = std::move(v);
    return true;
}

}  // namespace sonora::api
