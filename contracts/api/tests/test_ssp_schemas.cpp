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
#include <sstream>
#include <string>
#include <vector>

#include "sonora/api/agent_policy.h"
#include "sonora/json/json.h"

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
                              "maxItems", "x-ssp-kind", "x-ssp-op", "x-ssp-limit"};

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

void check_ops(const std::string& tool, const Value& schema) {
    const Value* ops = schema.find("x-ssp-op");
    const Value* kind = schema.find("x-ssp-kind");
    CHECK(kind != nullptr);
    if (kind == nullptr) return;
    if (kind->text() != "write") {
        CHECK(ops == nullptr);
        return;
    }
    CHECK(ops != nullptr && !ops->items().empty());
    if (ops == nullptr) return;
    for (const Value& op : ops->items()) {
        std::string why;
        if (!check_agent_op(op.text(), tool, why)) {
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
        if (r != nullptr && !check_agent_value(r->limit, number(*v), why) &&
            why.find(r->name) != std::string::npos) {
            ++refused;
        }
    }
    return refused;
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
    std::vector<fs::path> schemas;
    for (const auto& e : fs::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (n.size() > 12 && n.compare(n.size() - 12, 12, ".schema.json") == 0) {
            schemas.push_back(e.path());
        }
    }
    std::sort(schemas.begin(), schemas.end());
    CHECK(schemas.size() >= 38);
    bool begin_seen = false, bus_add_seen = false;
    for (const fs::path& p : schemas) {
        const std::string file = p.filename().string();
        const std::string name = file.substr(0, file.size() - 12);
        Value schema, good, bad;
        CHECK(load(p, schema));
        CHECK(keywords_known(schema, name));
        CHECK(schema.find("title") != nullptr && schema.find("title")->text() == name);
        CHECK(load(dir / "examples" / (name + ".valid.json"), good));
        CHECK(load(dir / "examples" / (name + ".invalid.json"), bad));
        if (!valid(schema, good)) {
            std::fprintf(stderr, "%s: the valid example is refused\n", name.c_str());
            ++failures;
        }
        if (valid(schema, bad)) {
            std::fprintf(stderr, "%s: the invalid example is accepted\n", name.c_str());
            ++failures;
        }
        check_limits(schema);
        if (name.compare(0, 9, "resource.") != 0) check_ops(name, schema);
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
    if (failures != 0) return 1;
    std::printf("api_ssp_schemas: ok (%zu schemas)\n", schemas.size());
    return 0;
}
