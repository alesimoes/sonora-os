// SPDX-License-Identifier: GPL-3.0-or-later
#include "schema_catalog.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

#include "sonora/api/agent_policy.h"

namespace sonora::agent::ssp {
namespace {

using json::Value;

constexpr const char* kSchemaSuffix = ".schema.json";

bool extension_key(const std::string& key) {
    return key == "annotations" || key.compare(0, 6, "x-ssp-") == 0;
}

bool ends_with(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

bool read_json(const std::filesystem::path& file, Value& out, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        error = file.filename().string() + ": cannot be read";
        return false;
    }
    std::ostringstream text;
    text << in.rdbuf();
    json::Error perr;
    if (!json::parse(text.str(), out, perr)) {
        error = file.filename().string() + ": " + perr.message;
        return false;
    }
    return true;
}

std::string text_of(const Value& doc, const char* key) {
    const Value* v = doc.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

std::vector<LimitedField> limited_fields(const Value& doc) {
    std::vector<LimitedField> out;
    const Value* props = doc.find("properties");
    if (!props || !props->is_object()) return out;
    for (const auto& [name, sub] : props->members()) {
        const std::string limit = sub.is_object() ? text_of(sub, "x-ssp-limit") : std::string();
        if (!limit.empty()) out.push_back(LimitedField{name, limit});
    }
    return out;
}

// The catalogue id a "command" kind tool runs when coverage.json does not
// say: a composite tool's row of kAgentCommandTools, else the id itself.
std::string default_command(const std::string& tool) {
    for (const api::AgentCommandTool& t : api::kAgentCommandTools)
        if (tool == t.tool) return t.command;
    return tool;
}

std::vector<ToolSpec> sorted(std::vector<ToolSpec> v) {
    std::sort(v.begin(), v.end(),
              [](const ToolSpec& a, const ToolSpec& b) { return a.name < b.name; });
    return v;
}

}  // namespace

Value plain_schema(const Value& schema) {
    if (schema.is_array()) {
        Value out = Value::array();
        for (const Value& item : schema.items()) out.push(plain_schema(item));
        return out;
    }
    if (!schema.is_object()) return schema;
    Value out = Value::object();
    for (const auto& [key, sub] : schema.members())
        if (!extension_key(key)) out.set(key, plain_schema(sub));
    return out;
}

bool SchemaCatalog::add_schema(const Value& doc, std::string& error) {
    const std::string id = text_of(doc, "title");
    const std::string kind = text_of(doc, "x-ssp-kind");
    if (id.empty() || kind.empty()) {
        error = "schema without a title or an x-ssp-kind";
        return false;
    }
    if (kind == "resource") return true;
    if (find(id)) {
        error = id + ": two schemas";
        return false;
    }
    ToolSpec spec;
    spec.name = id;
    spec.description = text_of(doc, "description");
    spec.kind = kind;
    spec.input_schema = plain_schema(doc);
    if (const Value* ops = doc.find("x-ssp-op"); ops && ops->is_array())
        for (const Value& op : ops->items())
            if (op.is_string()) spec.ops.push_back(op.text());
    spec.limits = limited_fields(doc);
    if (const Value* a = doc.find("annotations"); a && a->is_object()) spec.annotations = *a;
    if (kind == "command") {
        // A generated schema names its catalogue id itself (ADR-0341).
        const std::string own = text_of(doc, "x-ssp-command");
        spec.command = own.empty() ? default_command(id) : own;
    }
    specs_.push_back(std::move(spec));
    return true;
}

bool SchemaCatalog::apply_coverage(const Value& coverage, std::string& error) {
    const Value* entries = coverage.is_object() ? coverage.find("entries") : nullptr;
    if (!entries || !entries->is_array()) {
        error = "coverage.json: no entries";
        return false;
    }
    for (const Value& e : entries->items()) {
        if (!e.is_object() || text_of(e, "source") != "command") continue;
        const std::string tool = text_of(e, "tool");
        if (tool.empty()) continue;
        for (ToolSpec& spec : specs_) {
            // A "ui" tool (ui.command, sync.tracks; ADR-0380 U2) names many
            // ids or relays its own: UiProvider runs it, never as a command.
            if (spec.kind == "ui") continue;
            // Rows with an agent.* id are the session's own wire commands
            // (agent.begin, agent.measure, ...): their tools have providers
            // of their own and never run a catalogue command.
            const std::string id = text_of(e, "id");
            if (spec.name == tool && id.compare(0, 6, "agent.") != 0) spec.command = id;
        }
    }
    return true;
}

bool SchemaCatalog::load(const std::string& dir, std::string& error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (ends_with(name, kSchemaSuffix) && name != "coverage.schema.json")
            files.push_back(it->path());
    }
    if (ec) {
        error = "the ssp/1 schemas cannot be listed: " + ec.message();
        return false;
    }
    if (files.empty()) {
        error = "no ssp/1 schemas in the schema directory";
        return false;
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
        Value doc;
        if (!read_json(f, doc, error)) return false;
        if (!add_schema(doc, error)) {
            error = f.filename().string() + ": " + error;
            return false;
        }
    }
    Value coverage;
    if (!read_json(fs::path(dir) / "coverage.json", coverage, error)) return false;
    return apply_coverage(coverage, error);
}

const ToolSpec* SchemaCatalog::find(const std::string& id) const {
    for (const ToolSpec& s : specs_)
        if (s.name == id) return &s;
    return nullptr;
}

std::vector<ToolSpec> SchemaCatalog::of_kind(const std::string& kind) const {
    std::vector<ToolSpec> out;
    for (const ToolSpec& s : specs_)
        if (s.kind == kind) out.push_back(s);
    return sorted(std::move(out));
}

std::vector<ToolSpec> SchemaCatalog::commands() const {
    std::vector<ToolSpec> out;
    for (const ToolSpec& s : specs_)
        if (!s.command.empty()) out.push_back(s);
    return sorted(std::move(out));
}

}  // namespace sonora::agent::ssp
