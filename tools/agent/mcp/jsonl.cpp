// SPDX-License-Identifier: GPL-3.0-or-later
//
// --jsonl: one request object per line, no JSON-RPC envelope. Tools are
// named by their ssp id ("send.add"), not the MCP name.
//   {"id": 1, "tool": "session.read", "arguments": {...}}
//   {"id": 2, "resource": "ssp://about"}
//   {"id": 3, "list": "tools"}            ("tools" or "resources")
// Each gets one line back: the tool payload, or {"ok": false, "error": ...},
// with "id" echoed when the request had one.
#include "json_line.h"
#include "server.h"
#include "tool_payload.h"

namespace sonora::agent::mcp {
namespace {

using json::Value;

Value failure(const std::string& message) {
    Value r = Value::object();
    r.set("ok", Value::boolean(false));
    r.set("error", Value::string(message));
    return r;
}

std::string with_id(const Value* id, const Value& body) {
    if (!id) return to_line(body);
    Value r = Value::object();
    r.set("id", *id);
    for (const auto& [k, v] : body.members()) r.set(k, v);
    return to_line(r);
}

Value list_of(const ssp::Registry& registry, const std::string& what) {
    Value items = Value::array();
    if (what == "tools") {
        for (const auto& t : registry.tools()) {
            Value item = Value::object();
            item.set("name", Value::string(t.name));
            item.set("inputSchema", t.input_schema);
            if (t.annotations.is_object()) item.set("annotations", t.annotations);
            items.push(std::move(item));
        }
    } else {
        for (const auto& res : registry.resources())
            items.push(Value::string(res.uri));
    }
    Value r = Value::object();
    r.set("ok", Value::boolean(true));
    r.set("data", std::move(items));
    return r;
}

}  // namespace

Value tool_payload(const ssp::ToolResult& result) {
    Value r = Value::object();
    r.set("ok", Value::boolean(!result.is_error));
    if (result.is_error) {
        r.set("word", Value::string(result.word));
        r.set("message", Value::string(result.message));
    } else {
        r.set("data", result.data);
    }
    return r;
}

std::string jsonl_error(const std::string& message) {
    return to_line(failure(message));
}

bool Server::handle_jsonl(const std::string& line, std::string& reply) {
    Value msg;
    json::Error perr;
    if (!json::parse(line, msg, perr) || !msg.is_object()) {
        reply = jsonl_error("not a JSON object");
        return true;
    }
    const Value* id = msg.find("id");
    const Value* tool = msg.find("tool");
    const Value* resource = msg.find("resource");
    const Value* list = msg.find("list");

    if (tool && tool->is_string()) {
        const Value* args = msg.find("arguments");
        if (args && !args->is_object()) {
            reply = with_id(id, failure("arguments must be an object"));
            return true;
        }
        ssp::ToolResult result;
        const NeverCancelled ctx;
        if (registry_.call(tool->text(), args ? *args : Value::object(), ctx,
                           result) == ssp::Registry::CallStatus::UnknownTool) {
            reply = with_id(id, failure("unknown tool"));
            return true;
        }
        reply = with_id(id, tool_payload(result));
        return true;
    }
    if (resource && resource->is_string()) {
        Value body;
        std::string why;
        if (!registry_.read(resource->text(), body, why)) {
            reply = with_id(id, failure(why));
            return true;
        }
        Value r = Value::object();
        r.set("ok", Value::boolean(true));
        r.set("data", std::move(body));
        reply = with_id(id, r);
        return true;
    }
    if (list && list->is_string() &&
        (list->text() == "tools" || list->text() == "resources")) {
        reply = with_id(id, list_of(registry_, list->text()));
        return true;
    }
    reply = with_id(id, failure("expected \"tool\", \"resource\" or \"list\""));
    return true;
}

}  // namespace sonora::agent::mcp
