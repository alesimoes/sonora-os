// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_media.h"

#include <cstdint>
#include <utility>

#include <sonora/api/agent_import_file.h>
#include <sonora/api/agent_policy.h>

#include "track_plan.h"

namespace sonora::agent::ssp {

namespace {

constexpr const char* kTool = "source.import_file";
constexpr const char* kCommand = "session.import_audio";

std::string text_arg(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

ToolResult refuse(const std::string& why) {
    ToolResult r;
    r.is_error = true;
    r.word = api::kAgentPolicy;
    r.message = std::string(api::kAgentPolicy) + ": " + why;
    return r;
}

}  // namespace

bool import_file_argument(const json::Value& args, std::string& argument, std::string& why) {
    api::AgentImportFile req;
    req.path = text_arg(args, "path");
    // No climbing step: the path the operator reads in the audit is the file.
    if (req.path.empty() || req.path[0] != '/' || req.path.find("/../") != std::string::npos) {
        why = "source.import_file: path must be an absolute path";
        return false;
    }
    const std::string track = text_arg(args, "track");
    if (!track.empty() && !parse_object_id(track, "trk", req.track)) {
        why = "source.import_file: track \"" + track + "\" is not a track id; read it from ssp://session";
        return false;
    }
    std::int64_t at = 0;
    const json::Value* a = args.find("at");
    if (a && (!a->to_int64(at) || at < 0)) {
        why = "source.import_file: at is a session frame, 0 or more";
        return false;
    }
    req.at = static_cast<uint64_t>(at);
    req.name = text_arg(args, "name");
    argument = api::encode_agent_import_file(req);
    // The engine's decoder judges what it will read.
    api::AgentImportFile check;
    return api::decode_agent_import_file(argument, check, why);
}

std::vector<ToolSpec> MediaProvider::tools() const {
    std::vector<ToolSpec> out;
    if (const ToolSpec* s = catalog_.find(kTool)) {
        ToolSpec spec = *s;
        // The contract's pair, never the schema's word for it.
        spec.command = kCommand;
        out.push_back(std::move(spec));
    }
    return out;
}

ToolResult MediaProvider::call(const std::string& tool, const json::Value& args,
                               const CallContext&) {
    if (tool != kTool) return refuse(tool + " is not served here");
    std::string argument, why;
    if (!import_file_argument(args, argument, why)) return refuse(why);
    return session_.command(kTool, kCommand, argument, text_arg(args, "reason"));
}

}  // namespace sonora::agent::ssp
