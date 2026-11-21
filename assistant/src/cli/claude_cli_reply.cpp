// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the CLI printed -> EngineStatus / ClaudeResult (ADR-0332 §2, §4).
// The output formats are the headless ones recorded in
// brain/research/2026-11-21-presets-and-local-agent.md: `--output-format json`
// prints one `result` document, `stream-json` prints NDJSON events ending in
// one. The login and plan refusals are recognised from their text; the exact
// wording is a RUN item of FINAL-ACCEPTANCE, so anything unrecognised stays
// an EngineError with the CLI's own first line shown.
#include <algorithm>
#include <cctype>
#include <string>

#include "sonora/assistant/claude_cli_engine.h"
#include "sonora/assistant/claude_command.h"
#include "sonora/json/json.h"

namespace sonora::assistant {
namespace {

constexpr std::size_t kMaxDetailBytes = 200;
constexpr std::size_t kMaxProgressBytes = 120;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

std::string first_line(const std::string& text, std::size_t cap) {
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t end = text.find('\n', i);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(i, end - i);
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
            line.pop_back();
        std::size_t lead = 0;
        while (lead < line.size() && std::isspace(static_cast<unsigned char>(line[lead]))) ++lead;
        line.erase(0, lead);
        if (!line.empty()) return line.size() > cap ? line.substr(0, cap) : line;
        i = end + 1;
    }
    return {};
}

// None when the text is not a login or plan refusal.
Unavailable refusal_in(const std::string& text) {
    const std::string t = lower(text);
    if (contains(t, "not logged in") || contains(t, "/login") || contains(t, "please log in") ||
        contains(t, "invalid api key") || contains(t, "token has expired"))
        return Unavailable::NotLoggedIn;
    if (contains(t, "does not include claude code") || contains(t, "not available on your plan") ||
        (contains(t, "subscription") && contains(t, "upgrade")))
        return Unavailable::NotEntitled;
    return Unavailable::None;
}

ClaudeResult failure(Unavailable why, std::string detail = {}) {
    return ClaudeResult{why, {}, std::move(detail)};
}

// An exited-non-zero or is_error run: a recognised refusal, else EngineError
// with the first line the CLI printed about it.
ClaudeResult engine_error(const std::string& said, const std::string& err) {
    const Unavailable r = refusal_in(said + "\n" + err);
    if (r != Unavailable::None) return failure(r);
    std::string detail = first_line(err, kMaxDetailBytes);
    if (detail.empty()) detail = first_line(said, kMaxDetailBytes);
    return failure(Unavailable::EngineError, std::move(detail));
}

std::string string_member(const json::Value& v, const char* key) {
    const json::Value* m = v.find(key);
    return m && m->is_string() ? m->text() : std::string{};
}

bool is_type(const json::Value& v, const char* type) {
    return v.is_object() && string_member(v, "type") == type;
}

// The final `result` document. With --json-schema the reply is in
// structured_output; without one, `result` must itself be JSON.
ClaudeResult from_result_event(const json::Value& ev, const ClaudeRequest& request,
                               const std::string& err) {
    const json::Value* is_error = ev.find("is_error");
    const std::string subtype = string_member(ev, "subtype");
    const std::string said = string_member(ev, "result");
    if ((is_error && is_error->is_bool() && is_error->as_bool()) ||
        (!subtype.empty() && subtype != "success"))
        return engine_error(said.empty() ? subtype : said, err);

    std::string reply;
    const json::Value* structured = ev.find("structured_output");
    if (structured && !structured->is_null()) {
        std::string werr;
        if (!json::write(*structured, reply, werr)) return failure(Unavailable::BadReply);
    } else {
        json::Value parsed;
        json::Error perr;
        if (said.empty() || !json::parse(said, parsed, perr)) return failure(Unavailable::BadReply);
        reply = said;
    }
    if (request.accept && !request.accept(reply)) return failure(Unavailable::BadReply);
    return ClaudeResult{Unavailable::None, std::move(reply), {}};
}

bool sonora_tool(const std::string& name) {
    return name.compare(0, 13, "mcp__sonora__") == 0;
}

// system/init lists the tools the model may call; with `--tools ""` and our
// strict MCP config only ours may appear (ADR-0332 §2). Fails closed: a
// missing or malformed list counts as foreign when tools were enabled, since
// a CLI that renamed the field might also have ignored `--tools ""`.
bool init_offers_foreign_tool(const json::Value& ev, bool tools_enabled) {
    const json::Value* tools = ev.find("tools");
    if (!tools || !tools->is_array()) return tools_enabled;
    for (const json::Value& t : tools->items())
        if (!t.is_string() || !sonora_tool(t.text())) return true;
    return false;
}

// False when the event calls a tool outside Sonora's: the run did something
// we never allowed, so nothing it produced is trusted.
bool report_progress(const json::Value& ev,
                     const std::function<void(const ClaudeProgress&)>& progress) {
    const json::Value* message = ev.find("message");
    const json::Value* content = message ? message->find("content") : nullptr;
    if (!content || !content->is_array()) return true;
    for (const json::Value& block : content->items()) {
        if (!block.is_object()) continue;
        const std::string kind = string_member(block, "type");
        std::string text;
        if (kind == "text") {
            text = first_line(string_member(block, "text"), kMaxProgressBytes);
        } else if (kind == "tool_use") {
            const std::string name = string_member(block, "name");
            if (!sonora_tool(name)) return false;
            text = "calling " + first_line(name, 64);
        }
        if (progress && !text.empty()) progress(ClaudeProgress{text, -1});
    }
    return true;
}

ClaudeResult foreign_tool() {
    return failure(Unavailable::EngineError,
                   "Claude Code offered a tool outside Sonora's; request refused");
}

ClaudeResult from_stream(const std::string& out, const ClaudeRequest& request,
                         const std::string& err,
                         const std::function<void(const ClaudeProgress&)>& progress) {
    const bool tools_enabled = !request.mcp_config.empty();
    bool saw_init = false;
    std::size_t i = 0;
    while (i < out.size()) {
        std::size_t end = out.find('\n', i);
        if (end == std::string::npos) end = out.size();
        const std::string line = out.substr(i, end - i);
        i = end + 1;
        if (first_line(line, 1).empty()) continue;
        json::Value ev;
        json::Error perr;
        if (!json::parse(line, ev, perr)) return failure(Unavailable::BadReply);
        if (is_type(ev, "system") && string_member(ev, "subtype") == "init") {
            saw_init = true;
            if (init_offers_foreign_tool(ev, tools_enabled)) return foreign_tool();
        } else if (is_type(ev, "assistant")) {
            if (!report_progress(ev, progress)) return foreign_tool();
        } else if (is_type(ev, "result")) {
            if (tools_enabled && !saw_init) return foreign_tool();
            return from_result_event(ev, request, err);
        }
    }
    return failure(Unavailable::BadReply);
}

ClaudeResult from_document(const std::string& out, const ClaudeRequest& request,
                           const std::string& err) {
    json::Value doc;
    json::Error perr;
    if (!json::parse(out, doc, perr) || !is_type(doc, "result")) return failure(Unavailable::BadReply);
    return from_result_event(doc, request, err);
}

std::string auth_flag(const json::Value& doc) {
    for (const char* key : {"loggedIn", "logged_in"}) {
        const json::Value* v = doc.find(key);
        if (v && v->is_bool()) return v->as_bool() ? "yes" : "no";
    }
    return {};
}

}  // namespace

EngineStatus claude_status_from_probe(const ProcessOutcome& version,
                                      const ProcessOutcome* auth_status) {
    EngineStatus s;
    if (version.end != ProcessEnd::Exited) {
        s.reason = version.end == ProcessEnd::NotFound ? Unavailable::NotInstalled
                                                       : Unavailable::EngineError;
        return s;
    }
    if (version.exit_code != 0) {
        s.reason = Unavailable::EngineError;
        return s;
    }
    s.installed = true;
    s.version = first_line(version.out, 64);
    if (!claude_version_at_least(s.version, kMinClaudeCodeVersion)) {
        s.reason = Unavailable::NotInstalled;
        return s;
    }
    if (!auth_status || auth_status->end != ProcessEnd::Exited) {
        s.reason = auth_status && auth_status->end == ProcessEnd::NotFound
                       ? Unavailable::NotInstalled
                       : Unavailable::EngineError;
        return s;
    }
    // An unparsable status from a CLI that exited 0 is not proof of a
    // logout: the request itself will say so, as NotLoggedIn.
    json::Value doc;
    json::Error perr;
    const bool parsed = json::parse(auth_status->out, doc, perr) && doc.is_object();
    const std::string flag = parsed ? auth_flag(doc) : std::string{};
    const Unavailable refusal = refusal_in(auth_status->out + "\n" + auth_status->err);
    if (auth_status->exit_code != 0 || flag == "no") {
        s.reason = refusal == Unavailable::NotEntitled ? refusal : Unavailable::NotLoggedIn;
        return s;
    }
    if (refusal == Unavailable::NotEntitled) {
        s.logged_in = true;
        s.reason = refusal;
        return s;
    }
    s.logged_in = true;
    s.reason = Unavailable::None;
    return s;
}

ClaudeResult claude_result_from_outcome(
    const ProcessOutcome& outcome, const ClaudeRequest& request,
    const std::function<void(const ClaudeProgress&)>& progress) {
    const Unavailable status = claude_status_from_outcome(outcome);
    if (outcome.end != ProcessEnd::Exited) return failure(status);
    if (status == Unavailable::BadReply) return failure(status);
    if (outcome.exit_code != 0) {
        // The CLI may still have printed a result document saying why.
        json::Value doc;
        json::Error perr;
        std::string said;
        if (!request.stream && json::parse(outcome.out, doc, perr) && doc.is_object())
            said = string_member(doc, "result");
        else if (request.stream)
            said = outcome.out;
        return engine_error(said, outcome.err);
    }
    return request.stream ? from_stream(outcome.out, request, outcome.err, progress)
                          : from_document(outcome.out, request, outcome.err);
}

}  // namespace sonora::assistant
