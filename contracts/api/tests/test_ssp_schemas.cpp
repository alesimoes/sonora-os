// SPDX-License-Identifier: GPL-3.0-or-later
// ssp/1's public schemas (ADR-0337, docs/protocol/ssp/v1): every schema
// uses only the keywords this checker understands, accepts its valid
// example and refuses its invalid one; every operation a write tool names
// is on ADR-0338's allow-list with that tool; every x-ssp-limit names a
// policy range, and each out_of_range example is schema-valid but refused
// by the policy with the range in the message.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/api/agent_policy.h"
#include "sonora/api/ssp_file_name.h"
#include "sonora/json/json.h"
#include "sonora/command.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using sonora::json::Value;
using namespace sonora::api;

namespace {

bool load(const fs::path& p, Value& out) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    sonora::json::Error error;
    if (!in || !sonora::json::parse(ss.str(), out, error)) {
        std::fprintf(stderr, "cannot parse %s\n", p.string().c_str());
        return false;
    }
    return true;
}

const char* const kKnown[] = {"$schema", "$id", "title", "description", "type", "properties",
                              "required", "additionalProperties", "enum", "const", "minimum",
                              "maximum", "minLength", "maxLength", "items", "minItems",
                              "maxItems", "x-ssp-kind", "x-ssp-op", "x-ssp-limit",
                              "x-ssp-command", "x-ssp-effects", "x-ssp-runs",
                              "annotations"};

// A keyword this checker would ignore would pass anything: refuse it.
bool keywords_known(const Value& s, const std::string& where) {
    if (!s.is_object()) return true;
    bool ok = true;
    for (const auto& kv : s.members()) {
        if (std::find_if(std::begin(kKnown), std::end(kKnown),
                         [&](const char* k) { return kv.first == k; }) == std::end(kKnown)) {
            std::fprintf(stderr, "%s: unknown keyword %s\n", where.c_str(), kv.first.c_str());
            ok = false;
        }
    }
    if (const Value* p = s.find("properties")) {
        for (const auto& kv : p->members()) ok = keywords_known(kv.second, where) && ok;
    }
    if (const Value* i = s.find("items")) ok = keywords_known(*i, where) && ok;
    return ok;
}

double number(const Value& v) {
    double d = 0;
    v.to_double(d);
    return d;
}

bool type_is(const Value& v, const std::string& t) {
    if (t == "object") return v.is_object();
    if (t == "array") return v.is_array();
    if (t == "string") return v.is_string();
    if (t == "boolean") return v.is_bool();
    if (t == "number") return v.is_number();
    if (t == "integer") return v.is_number() && v.is_integer_lexeme();
    return v.is_null();
}

std::size_t utf8_length(const std::string& s) {
    return static_cast<std::size_t>(
        std::count_if(s.begin(), s.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}

bool valid(const Value& s, const Value& v) {
    if (const Value* t = s.find("type")) {
        if (!type_is(v, t->text())) return false;
    }
    if (const Value* e = s.find("enum")) {
        if (std::none_of(e->items().begin(), e->items().end(),
                         [&](const Value& x) { return x == v; })) {
            return false;
        }
    }
    if (const Value* c = s.find("const")) {
        if (!(*c == v)) return false;
    }
    if (v.is_number()) {
        if (const Value* m = s.find("minimum")) {
            if (number(v) < number(*m)) return false;
        }
        if (const Value* m = s.find("maximum")) {
            if (number(v) > number(*m)) return false;
        }
    }
    if (v.is_string()) {
        if (const Value* m = s.find("minLength")) {
            if (utf8_length(v.text()) < static_cast<std::size_t>(number(*m))) return false;
        }
        if (const Value* m = s.find("maxLength")) {
            if (utf8_length(v.text()) > static_cast<std::size_t>(number(*m))) return false;
        }
    }
    if (v.is_array()) {
        if (const Value* m = s.find("minItems")) {
            if (v.items().size() < static_cast<std::size_t>(number(*m))) return false;
        }
        if (const Value* m = s.find("maxItems")) {
            if (v.items().size() > static_cast<std::size_t>(number(*m))) return false;
        }
        if (const Value* i = s.find("items")) {
            for (const Value& x : v.items()) {
                if (!valid(*i, x)) return false;
            }
        }
    }
    if (v.is_object()) {
        const Value* props = s.find("properties");
        if (const Value* r = s.find("required")) {
            for (const Value& k : r->items()) {
                if (v.find(k.text()) == nullptr) return false;
            }
        }
        const Value* extra = s.find("additionalProperties");
        for (const auto& kv : v.members()) {
            const Value* ps = props != nullptr ? props->find(kv.first) : nullptr;
            if (ps == nullptr) {
                if (extra != nullptr && extra->is_bool() && !extra->as_bool()) return false;
                continue;
            }
            if (!valid(*ps, kv.second)) return false;
        }
    }
    return true;
}

bool listed(const std::string& id, const char* const* begin, const char* const* end);

void check_ops(const std::string& tool, const Value& schema) {
    const Value* ops = schema.find("x-ssp-op");
    const Value* kind = schema.find("x-ssp-kind");
    CHECK(kind != nullptr);
    if (kind == nullptr) return;
    if (kind->text() == "command") {
        // Runs a catalogue command through agent.command (ADR-0341): no op
        // of its own to stage, so no allow-list row; it carries the id.
        const Value* cmd = schema.find("x-ssp-command");
        CHECK(ops == nullptr && cmd != nullptr && sonora::find_command(cmd->text()) != nullptr);
        CHECK(cmd == nullptr || cmd->text() == tool);
        return;
    }
    if (kind->text() == "file") {
        // A session, file or bounce tool (slice T3f): the one command it
        // runs is named, so its destructiveness is the id's, as for "command".
        CHECK(ops == nullptr && schema.find("x-ssp-runs") != nullptr);
        return;
    }
    if (kind->text() != "write") {
        CHECK(ops == nullptr);
        return;
    }
    CHECK(ops != nullptr && !ops->items().empty());
    if (ops == nullptr) return;
    for (const Value& op : ops->items()) {
        std::string why;
        if (find_agent_op(op.text()) == nullptr) {
            // Not on ADR-0338's Careful list (the forbidden ops, and the edit
            // ops it never named): a Full-only tool (ADR-0341). Careful must
            // refuse it, Full admit it.
            CHECK(!check_agent_op(AgentProfile::Careful, op.text(), tool, why));
            if (!check_agent_op(AgentProfile::Full, op.text(), tool, why)) {
                std::fprintf(stderr, "%s: %s\n", tool.c_str(), why.c_str());
                ++failures;
            }
            continue;
        }
        if (!check_agent_op(AgentProfile::Careful, op.text(), tool, why)) {
            std::fprintf(stderr, "%s: %s\n", tool.c_str(), why.c_str());
            ++failures;
        }
    }
    const Value* reason = schema.find("required");
    bool has_reason = false;
    for (const Value& r : reason->items()) has_reason = has_reason || r.text() == "reason";
    CHECK(has_reason);
}

// Each x-ssp-limit field of an out_of_range example is refused by policy.
int out_of_range_refusals(const Value& schema, const Value& example) {
    int refused = 0;
    for (const auto& kv : schema.find("properties")->members()) {
        const Value* lim = kv.second.find("x-ssp-limit");
        const Value* v = example.find(kv.first);
        if (lim == nullptr || v == nullptr) continue;
        const AgentRange* r = find_agent_range(lim->text());
        std::string why;
        if (r != nullptr && !check_agent_value(AgentProfile::Careful, r->limit, number(*v), why) &&
            why.find(r->name) != std::string::npos) {
            ++refused;
        }
    }
    return refused;
}

bool hint(const Value& a, const char* key, bool& out) {
    const Value* v = a.find(key);
    if (v == nullptr || !v->is_bool()) return false;
    out = v->as_bool();
    return true;
}

// ADR-0341: every tool carries MCP annotations; a read is read-only, a
// write never is, a removal is destructive, nothing reaches outside Sonora.
void check_annotations(const std::string& tool, const Value& schema) {
    const Value* a = schema.find("annotations");
    const Value* kind = schema.find("x-ssp-kind");
    bool ro = false, destructive = false, idempotent = false, open_world = true;
    const bool ok = a != nullptr && a->is_object() && a->members().size() == 4 &&
                    hint(*a, "readOnlyHint", ro) && hint(*a, "destructiveHint", destructive) &&
                    hint(*a, "idempotentHint", idempotent) &&
                    hint(*a, "openWorldHint", open_world);
    if (!ok || kind == nullptr) {
        std::fprintf(stderr, "%s: annotations missing or malformed\n", tool.c_str());
        ++failures;
        return;
    }
    CHECK(!open_world);
    if (kind->text() == "read") CHECK(ro && !destructive);
    if (kind->text() == "write") CHECK(!ro);
    if (kind->text() == "command") {
        // The id decides, as agent.command's check does (ADR-0341 section 5).
        const Value* cmd = schema.find("x-ssp-command");
        CHECK(cmd != nullptr && destructive == agent_command_destructive(cmd->text()));
        return;
    }
    if (kind->text() == "file") {
        const Value* runs = schema.find("x-ssp-runs");
        CHECK(runs != nullptr && destructive == agent_command_destructive(runs->text()));
        return;
    }
    const bool removal = tool.size() > 7 && tool.compare(tool.size() - 7, 7, ".remove") == 0;
    // A write that overwrites what was there (insert.replace drops the old
    // plug-in's state) is destructive as the C3 contract reads ADR-0341 §5;
    // it is named here, as the destructive command ids are in the contract.
    static const char* const kOverwritingWrites[] = {"insert.replace"};
    const bool overwrites =
        agent_command_destructive(tool) ||
        std::any_of(std::begin(kOverwritingWrites), std::end(kOverwritingWrites),
                    [&](const char* x) { return tool == x; });
    CHECK(destructive == (removal || overwrites));
}

bool listed(const std::string& id, const char* const* begin, const char* const* end) {
    return std::any_of(begin, end, [&](const char* x) { return id == x; });
}

// ADR-0341's coverage table: schema-valid, sorted, each entry exposed or
// excluded with a reason, every tool a schema that stages the op, and the
// never lists excluded.
void check_coverage(const fs::path& dir) {
    Value schema, table;
    CHECK(load(dir / "coverage.schema.json", schema));
    CHECK(load(dir / "coverage.json", table));
    CHECK(keywords_known(schema, "coverage"));
    if (!valid(schema, table)) {
        std::fprintf(stderr, "coverage.json does not match coverage.schema.json\n");
        ++failures;
        return;
    }
    std::string previous;
    std::size_t never_ops = 0, never_commands = 0;
    for (const Value& e : table.find("entries")->items()) {
        const std::string id = e.find("id")->text();
        const std::string source = e.find("source")->text();
        const Value* tool = e.find("tool");
        const Value* excluded = e.find("excluded");
        if (!(previous < id)) std::fprintf(stderr, "coverage: %s out of order\n", id.c_str());
        CHECK(previous < id);
        previous = id;
        CHECK((tool == nullptr) != (excluded == nullptr));
        CHECK(excluded == nullptr || e.find("why") != nullptr);
        if (source == "command") CHECK(sonora::find_command(id) != nullptr);
        const bool never_op = listed(id, std::begin(kAgentNeverOps), std::end(kAgentNeverOps));
        if (never_op) {
            CHECK(source == "op");
            ++never_ops;
        }
        if (listed(id, std::begin(kAgentNeverCommands), std::end(kAgentNeverCommands))) {
            CHECK(excluded != nullptr && excluded->text() == "system");
            ++never_commands;
        }
        if (tool == nullptr) continue;
        Value ts;
        if (!load(dir / (sonora::api::ssp_file_stem(tool->text()) + ".schema.json"), ts)) {
            ++failures;
            continue;
        }
        if (never_op) {
            // ADR-0380 §4: a never op has a tool only when the engine mints
            // it for a staged command (source.import_file's AddSource).
            const Value* runs = ts.find("x-ssp-runs");
            CHECK(runs != nullptr && agent_command_staged(tool->text(), runs->text()));
        }
        if (source == "op") {
            // A write tool stages the op (x-ssp-op); a command tool makes it
            // when the engine runs the command (x-ssp-effects, ADR-0341).
            const Value* ops = ts.find("x-ssp-op");
            if (ops == nullptr) ops = ts.find("x-ssp-effects");
            CHECK(ops != nullptr && std::any_of(ops->items().begin(), ops->items().end(),
                                                [&](const Value& o) { return o.text() == id; }));
        }
    }
    CHECK(never_ops == std::size(kAgentNeverOps));
    CHECK(never_commands == std::size(kAgentNeverCommands));
}

void check_limits(const Value& s) {
    const Value* props = s.find("properties");
    if (props == nullptr) return;
    for (const auto& kv : props->members()) {
        if (const Value* lim = kv.second.find("x-ssp-limit")) {
            CHECK(find_agent_range(lim->text()) != nullptr);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_ssp_schemas <docs/protocol/ssp/v1>\n");
        return 2;
    }
    const fs::path dir = argv[1];
    // A Windows device name before the first dot moves the file, never the id.
    CHECK(sonora::api::ssp_file_stem("aux.add") == "_aux.add");
    CHECK(sonora::api::ssp_file_stem("AUX.add") == "_AUX.add");
    CHECK(sonora::api::ssp_file_stem("com1.x") == "_com1.x");
    CHECK(sonora::api::ssp_file_stem("bus.add") == "bus.add");
    CHECK(sonora::api::ssp_file_stem("auxiliary.add") == "auxiliary.add");
    CHECK(sonora::api::ssp_file_stem("com10.x") == "com10.x");
    std::vector<fs::path> schemas;
    for (const auto& e : fs::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (n.size() > 12 && n.compare(n.size() - 12, 12, ".schema.json") == 0 &&
            n != "coverage.schema.json") {
            schemas.push_back(e.path());
        }
    }
    std::sort(schemas.begin(), schemas.end());
    CHECK(schemas.size() >= 38);
    bool begin_seen = false, bus_add_seen = false;
    for (const fs::path& p : schemas) {
        // The id is the title; the file is named by ssp_file_stem (a Windows
        // device name such as aux gets a leading underscore).
        const std::string file = p.filename().string();
        const std::string stem = file.substr(0, file.size() - 12);
        Value schema, good, bad;
        CHECK(load(p, schema));
        const std::string name = schema.find("title") ? schema.find("title")->text() : "";
        CHECK(keywords_known(schema, name));
        if (sonora::api::ssp_file_stem(name) != stem) {
            std::fprintf(stderr, "%s: file name is not ssp_file_stem(\"%s\")\n", file.c_str(),
                         name.c_str());
            ++failures;
        }
        CHECK(load(dir / "examples" / (stem + ".valid.json"), good));
        CHECK(load(dir / "examples" / (stem + ".invalid.json"), bad));
        if (!valid(schema, good)) {
            std::fprintf(stderr, "%s: the valid example is refused\n", name.c_str());
            ++failures;
        }
        if (valid(schema, bad)) {
            std::fprintf(stderr, "%s: the invalid example is accepted\n", name.c_str());
            ++failures;
        }
        check_limits(schema);
        if (name.compare(0, 9, "resource.") != 0) {
            check_ops(name, schema);
            check_annotations(name, schema);
        }
        const fs::path oor = dir / "examples" / (name + ".out_of_range.json");
        if (fs::exists(oor)) {
            Value v;
            CHECK(load(oor, v));
            CHECK(valid(schema, v));
            CHECK(out_of_range_refusals(schema, v) >= 1);
        }
        begin_seen = begin_seen || name == "agent.begin";
        bus_add_seen = bus_add_seen || name == "bus.add";
    }
    CHECK(begin_seen && bus_add_seen);
    check_coverage(dir);
    if (failures != 0) return 1;
    std::printf("api_ssp_schemas: ok (%zu schemas)\n", schemas.size());
    return 0;
}
