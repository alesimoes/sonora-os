// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_session.h"

#include <cmath>
#include <cstdint>
#include <utility>

#include <sonora/api/agent_policy.h>
#include <sonora/api/autosave_restore.h>
#include <sonora/api/bounce.h>
#include <sonora/model/op_codec.h>
#include <sonora/model/operations.h>
#include <sonora/model/session_file.h>

#include "refusal.h"

namespace sonora::agent::ssp {

// session.import, session.open and session.discard_autosave need their
// kAgentCommandTools / kAgentDestructiveCommands rows (a contract request of
// this slice); until then the contract's check refuses them by name, and an
// engine without a handler refuses the id: closed either way.
const SessionWriteTool kSessionWriteTools[] = {
    {"bounce.mix", "mix.bounce"},
    {"session.save", "app.save"},
    {"session.save_as", "app.save_as"},
    {"session.import", "session.import_audio"},
    {"session.open", "session.open"},
    {"session.discard_autosave", "session.discard_autosave"},
    {"session.relink", ""},
    {"session.settings", ""},
};
const std::size_t kSessionWriteToolCount = sizeof kSessionWriteTools / sizeof kSessionWriteTools[0];

namespace {

std::string text_arg(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

bool int_arg(const json::Value& args, const char* key, std::int64_t& out) {
    const json::Value* v = args.find(key);
    return v && v->to_int64(out);
}

const SessionWriteTool* find_tool(const std::string& tool) {
    for (std::size_t i = 0; i < kSessionWriteToolCount; ++i)
        if (tool == kSessionWriteTools[i].tool) return &kSessionWriteTools[i];
    return nullptr;
}

ToolResult refuse(const std::string& why) {
    ToolResult r;
    r.is_error = true;
    r.word = api::kAgentPolicy;
    r.message = std::string(api::kAgentPolicy) + ": " + why;
    return r;
}

bool ends_with(const std::string& s, const char* tail) {
    const std::string t(tail);
    return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

// Absolute, and no ".." step: the engine resolves the session folder from it
// and a climbing path would name another session's files.
bool plain_absolute(const std::string& path) {
    return !path.empty() && path[0] == '/' && path.find("/../") == std::string::npos &&
           !ends_with(path, "/..");
}

bool session_file_arg(const std::string& tool, const json::Value& args, std::string& file,
                      std::string& why) {
    file = text_arg(args, "file");
    if (!plain_absolute(file) || !ends_with(file, ".sonora")) {
        why = tool + ": file must be an absolute path ending in \".sonora\"";
        return false;
    }
    return true;
}

bool bounce_argument(const json::Value& args, std::string& argument, std::string& why) {
    api::BounceOptions o;
    if (text_arg(args, "mode") == "realtime") o.mode = api::BounceMode::RealTime;
    const std::string file = text_arg(args, "file");
    if (!file.empty() && !api::parse_bounce_file(file, o.file)) {
        why = "bounce.mix: file \"" + file + "\" is not a bounce file type";
        return false;
    }
    const std::string format = text_arg(args, "format");
    if (format == "int16") o.format = api::BounceFormat::Int16;
    if (format == "float32") o.format = api::BounceFormat::Float32;
    std::int64_t n = 0;
    if (int_arg(args, "start", n)) o.start = static_cast<std::uint64_t>(n);
    if (int_arg(args, "end", n)) o.end = static_cast<std::uint64_t>(n);
    if (int_arg(args, "preroll", n)) o.preroll = static_cast<std::uint64_t>(n);
    if (int_arg(args, "sample_rate", n)) o.sample_rate = static_cast<std::uint32_t>(n);
    if (o.end != 0 && o.end <= o.start) {
        why = "bounce.mix: end must be after start";
        return false;
    }
    const json::Value* lufs = args.find("normalise_lufs");
    double target = 0;
    if (lufs && lufs->to_double(target)) {
        o.normalise = true;
        o.target_lufs = target;
    }
    const json::Value* drop = args.find("stop_on_dropout");
    o.stop_on_dropout = drop && drop->is_bool() && drop->as_bool();
    if (o.stop_on_dropout && o.mode != api::BounceMode::RealTime) {
        why = "bounce.mix: stop_on_dropout applies to a realtime bounce only";
        return false;
    }
    o.name = text_arg(args, "name");
    if (o.name.find('/') != std::string::npos) {
        why = "bounce.mix: name is a file name, not a path";
        return false;
    }
    argument = api::format_bounce_argument(o);
    // The engine's own parser judges the pairs (FLAC and float, a rate
    // with a lossy file); refusing here names the field before a round trip.
    api::BounceOptions check;
    return api::parse_bounce_argument(argument, check, why);
}

}  // namespace

bool session_command_argument(const std::string& tool, const json::Value& args,
                              std::string& argument, std::string& why) {
    argument.clear();
    if (tool == "bounce.mix") return bounce_argument(args, argument, why);
    if (tool == "session.save" || tool == "session.discard_autosave") return true;
    if (tool == "session.save_as") return session_file_arg(tool, args, argument, why);
    if (tool == "session.open") {
        if (!session_file_arg(tool, args, argument, why)) return false;
        const json::Value* r = args.find("restore_autosave");
        if (r && r->is_bool() && r->as_bool())
            argument = std::string(api::kLoadRestoreAutosavePrefix) + argument;
        return true;
    }
    if (tool == "session.import") {
        argument = text_arg(args, "file");
        if (!plain_absolute(argument)) {
            why = "session.import: file must be an absolute path";
            return false;
        }
        return true;
    }
    why = tool + " takes no command argument";
    return false;
}

std::vector<ToolSpec> SessionWriteProvider::tools() const {
    std::vector<ToolSpec> out;
    for (std::size_t i = 0; i < kSessionWriteToolCount; ++i) {
        const ToolSpec* s = catalog_.find(kSessionWriteTools[i].tool);
        if (!s) continue;   // no schema, not offered
        ToolSpec spec = *s;
        // The id the gate checks with check_agent_command: the table's, so
        // a schema cannot point the tool at another command.
        spec.command = kSessionWriteTools[i].command;
        out.push_back(std::move(spec));
    }
    return out;
}

ToolResult SessionWriteProvider::call(const std::string& tool, const json::Value& args,
                                      const CallContext&) {
    const SessionWriteTool* t = find_tool(tool);
    if (!t) return refuse(tool + " is not served here");
    if (tool == "session.relink") return relink(args);
    if (tool == "session.settings") return settings(args);
    // Opening a session or reverting to the saved file drops unsaved work:
    // it runs only once the contract lists it destructive, so Review (and,
    // after C3, every mode) holds it for the operator.
    if ((tool == "session.open" || tool == "session.discard_autosave") &&
        !api::agent_command_destructive(t->command))
        return refuse(tool + " waits for its kAgentDestructiveCommands row in the contract");
    std::string argument, why;
    if (!session_command_argument(tool, args, argument, why)) return refuse(why);
    return session_.command(tool, t->command, argument, text_arg(args, "reason"));
}

ToolResult SessionWriteProvider::relink(const json::Value& args) {
    std::int64_t source = 0;
    const std::string path = text_arg(args, "path");
    if (!int_arg(args, "source", source) || source < 1) return refuse("session.relink: no source id");
    if (!plain_absolute(path)) return refuse("session.relink: path must be an absolute path");
    model::RelinkSource op;
    op.source = static_cast<model::Id>(source);
    op.path = path;
    std::string bytes, why;
    if (!model::encode_operation(model::Operation(op), bytes, why)) return refuse(why);
    return session_.apply("session.relink", text_arg(args, "reason"), {std::move(bytes)});
}

// SetSettings replaces every setting, so the tool starts from the staged
// copy's and changes only what it names: a rename never resets the tempo.
ToolResult SessionWriteProvider::settings(const json::Value& args) {
    std::string bytes;
    ToolResult refusal;
    if (!session_.read(bytes, refusal)) return refusal;
    model::Loaded loaded;
    model::LoadError error;
    if (!model::deserialize(bytes, loaded, error))
        return refuse("session.settings: the staged session does not read: " + error.text());
    model::SetSettings op;
    op.settings = loaded.snapshot.settings;
    const std::string name = text_arg(args, "name");
    if (!name.empty()) op.settings.name = name;
    std::string encoded, why;
    if (!model::encode_operation(model::Operation(op), encoded, why)) return refuse(why);
    return session_.apply("session.settings", text_arg(args, "reason"), {std::move(encoded)});
}

}  // namespace sonora::agent::ssp
