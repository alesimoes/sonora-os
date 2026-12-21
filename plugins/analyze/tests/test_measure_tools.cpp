// SPDX-License-Identifier: GPL-3.0-or-later
//
// The proposed SSP v1 measurement tools (plan finisher.role_rack, S0b):
//   1. each of the seven tools has a schema in docs/protocol/ssp/v1/proposed/
//      named by its title, marked proposed, read-only unless it writes;
//   2. its valid example passes the schema and its invalid example fails;
//   3. the fake handler answers the valid example: a render id, a
//      validator-clean sonora.measure_report v1 of the right kind, or one
//      undo step for finisher.apply.
// The subset of JSON Schema below is the one those files use; a keyword
// outside it fails the test, so a schema cannot rely on an unchecked rule.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>

#include "sonora/analyze/measure/measure_tool_fakes.h"

using namespace sonora::analyze::measure;
using sonora::json::Value;

static int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, \
                         #cond);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

static bool load(const std::string& path, Value& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    sonora::json::Error e;
    return sonora::json::parse(ss.str(), out, e);
}

static bool known_keywords(const Value& s) {
    static const char* const kKnown[] = {
        "$schema", "$id", "title", "description", "x-ssp-kind", "x-ssp-status", "annotations",
        "x-ssp-runs",
        "type", "properties", "required", "additionalProperties", "enum", "minLength",
        "maxLength", "minItems", "maxItems", "items", "minimum", "exclusiveMinimum",
        "pattern", "maxProperties"};
    for (const auto& m : s.members()) {
        bool ok = false;
        for (const char* k : kKnown) ok = ok || m.first == k;
        if (!ok) {
            std::fprintf(stderr, "unknown schema keyword %s\n", m.first.c_str());
            return false;
        }
        if (m.first == "properties")
            for (const auto& p : m.second.members()) ok = ok && known_keywords(p.second);
        if ((m.first == "items" || m.first == "additionalProperties") && m.second.is_object())
            ok = ok && known_keywords(m.second);
        if (!ok) return false;
    }
    return true;
}

static double num(const Value& v) {
    double d = 0;
    v.to_double(d);
    return d;
}

static bool type_ok(const std::string& t, const Value& v) {
    if (t == "object") return v.is_object();
    if (t == "array") return v.is_array();
    if (t == "string") return v.is_string();
    if (t == "number") return v.is_number();
    if (t == "boolean") return v.is_bool();
    return false;
}

static bool valid(const Value& s, const Value& v) {
    if (const Value* t = s.find("type"); t && !type_ok(t->text(), v)) return false;
    if (const Value* e = s.find("enum")) {
        bool hit = false;
        for (const Value& x : e->items()) hit = hit || x == v;
        if (!hit) return false;
    }
    if (v.is_string()) {
        const double n = static_cast<double>(v.text().size());
        if (const Value* m = s.find("minLength"); m && n < num(*m)) return false;
        if (const Value* m = s.find("maxLength"); m && n > num(*m)) return false;
        if (const Value* p = s.find("pattern"); p && !std::regex_search(v.text(), std::regex(p->text())))
            return false;
    }
    if (v.is_number()) {
        if (const Value* m = s.find("minimum"); m && num(v) < num(*m)) return false;
        if (const Value* m = s.find("exclusiveMinimum"); m && num(v) <= num(*m)) return false;
    }
    if (v.is_array()) {
        const double n = static_cast<double>(v.items().size());
        if (const Value* m = s.find("minItems"); m && n < num(*m)) return false;
        if (const Value* m = s.find("maxItems"); m && n > num(*m)) return false;
        if (const Value* it = s.find("items"))
            for (const Value& x : v.items())
                if (!valid(*it, x)) return false;
    }
    if (v.is_object()) {
        if (const Value* m = s.find("maxProperties"); m && v.members().size() > num(*m)) return false;
        if (const Value* req = s.find("required"))
            for (const Value& k : req->items())
                if (!v.find(k.text())) return false;
        const Value* props = s.find("properties");
        const Value* extra = s.find("additionalProperties");
        for (const auto& m : v.members()) {
            const Value* ps = props ? props->find(m.first) : nullptr;
            if (ps) {
                if (!valid(*ps, m.second)) return false;
            } else if (extra && extra->is_bool() && !extra->as_bool()) {
                return false;
            } else if (extra && extra->is_object() && !valid(*extra, m.second)) {
                return false;
            }
        }
    }
    return true;
}

static bool exists(const std::string& path) {
    std::ifstream f(path);
    return f.good();
}

// A tool still proposed is read from `proposed_dir`; one promoted into the
// live catalog (render.subset, render.solo: #1339) from `live_dir`, where it
// no longer carries x-ssp-status "proposed".
static void check_tool(const std::string& proposed_dir, const std::string& live_dir, const char* tool,
                       FakeMeasureTools& fakes) {
    Value schema, good, bad;
    const std::string t = tool;
    const bool promoted = !exists(proposed_dir + "/" + t + ".schema.json");
    const std::string& dir = promoted ? live_dir : proposed_dir;
    if (!load(dir + "/" + t + ".schema.json", schema) ||
        !load(dir + "/examples/" + t + ".valid.json", good) ||
        !load(dir + "/examples/" + t + ".invalid.json", bad)) {
        std::fprintf(stderr, "%s: schema or example missing\n", tool);
        ++failures;
        return;
    }
    CHECK(known_keywords(schema));
    CHECK(schema.find("title") && schema.find("title")->text() == t);
    if (promoted) CHECK(!schema.find("x-ssp-status"));
    else CHECK(schema.find("x-ssp-status") && schema.find("x-ssp-status")->text() == "proposed");
    const Value* ann = schema.find("annotations");
    CHECK(ann && ann->find("readOnlyHint"));
    const bool writes = t == "finisher.apply";
    if (ann && ann->find("readOnlyHint")) CHECK(ann->find("readOnlyHint")->as_bool() == !writes);
    CHECK(schema.find("x-ssp-kind")->text() == (writes ? "write" : "action"));
    if (!valid(schema, good)) {
        std::fprintf(stderr, "%s: valid example refused\n", tool);
        ++failures;
    }
    if (valid(schema, bad)) {
        std::fprintf(stderr, "%s: invalid example accepted\n", tool);
        ++failures;
    }
    Value out;
    std::string e;
    if (!fakes.call(t, good, out, e)) {
        std::fprintf(stderr, "%s: fake refused the valid example: %s\n", tool, e.c_str());
        ++failures;
        return;
    }
    if (t.compare(0, 7, "render.") == 0) CHECK(out.find("render") != nullptr);
    if (t.compare(0, 8, "measure.") == 0 || t == "role.profile") {
        MeasureReport r;
        CHECK(from_json(out, r, e));
        const ReportKind want = t == "measure.compare" ? ReportKind::Compare
                                : t == "role.profile"  ? ReportKind::RoleProfile
                                                       : ReportKind::Measure;
        CHECK(r.kind == want);
    }
    if (writes) CHECK(out.find("undo_steps") && out.find("undo_steps")->text() == "1");
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: test_analyze_measure_tools <ssp/v1/proposed> <ssp/v1>\n");
        return 2;
    }
    FakeMeasureTools fakes;
    for (const char* tool : FakeMeasureTools::kTools) check_tool(argv[1], argv[2], tool, fakes);
    Value out;
    std::string e;
    CHECK(!fakes.call("mix.guess", Value::object(), out, e));
    // A section the schema would also refuse is refused by the fake path.
    Value args;
    sonora::json::Error pe;
    sonora::json::parse(R"({"render":"r","sections":[{"start_s":5,"end_s":2}]})", args, pe);
    CHECK(!fakes.call("measure.file", args, out, e));
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("measure tools: ok");
    return 0;
}
