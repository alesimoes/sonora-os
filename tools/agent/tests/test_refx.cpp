// SPDX-License-Identifier: GPL-3.0-or-later
//
// analyze.reference_fx and plan.propose(from_refx) (reference_fx plan 3.2,
// ADR-0339/0346): schemas, the privacy rule on what leaves the server, the
// report id the planner takes, and that no two providers claim one tool.
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <cmath>
#include <string>
#include <vector>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../policy/session_policy.h"
#include "../ssp/about_provider.h"
#include "../ssp/refx_provider.h"
#include "../ssp/refx_style.h"
#include "../ssp/registry.h"
#include "../ssp/schema.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "fakes.h"

using namespace sonora::agent;
using sonora::json::Value;
using testing::parse_or_null;

namespace {

const std::string kSha(64, 'a');

// The vocal's reverb as the search leaves it (refx_slots.cpp), and a drums
// step that must not be the one picked.
const char* const kChain =
    R"(,"chain":[{"role":"drums","plugin_id":"reverb","params":[{"id":"decay","value":0.6}]},)"
    R"({"role":"vocal","plugin_id":"chorus","params":[]},)"
    R"({"role":"vocal","plugin_id":"reverb","params":[{"id":"decay","value":1.5},)"
    R"({"id":"low_ratio","value":1.1},{"id":"high_ratio","value":0.5},{"id":"predelay","value":10},)"
    R"({"id":"size","value":70},{"id":"low_cut","value":150},{"id":"high_cut","value":20000},)"
    R"({"id":"width","value":100},{"id":"mix","value":20}]}])";

Value report_with(const std::string& extra_key = std::string(), const char* chain = kChain) {
    std::string text = R"({"format":"sonora.refx/1","reference":{"sha256":")" + kSha +
                       R"(","duration_s":10,"sample_rate":48000,"tempo_bpm":100})" + chain;
    if (!extra_key.empty()) text += ",\"" + extra_key + "\":\"x\"";
    return parse_or_null(text + "}");
}

class FakeAnalyzer final : public ssp::RefxAnalyzer {
public:
    Value report = report_with();
    bool ok = true;
    int calls = 0;
    ssp::RefxRequest last;
    bool analyze(const ssp::RefxRequest& r, const ssp::CallContext&, Value& out,
                 std::string& why) override {
        ++calls;
        last = r;
        if (!ok) {
            why = "reference unreadable";
            return false;
        }
        out = report;
        return true;
    }
};

class FakeProposer final : public ssp::SpaceProposer {
public:
    std::string style, reason;
    int calls = 0;
    std::vector<sonora::api::RefStyleRegistration> registered;
    std::string refuse_register;   // non-empty: the engine refuses with it
    ssp::ToolResult register_style(const sonora::api::RefStyleRegistration& s,
                                   const std::string&) override {
        ssp::ToolResult res;
        if (!refuse_register.empty()) {
            res.is_error = true;
            res.word = "refused";
            res.message = refuse_register;
            return res;
        }
        registered.push_back(s);
        res.data = Value::object();
        return res;
    }
    ssp::ToolResult propose(const std::string& s, const std::string& r) override {
        ++calls;
        style = s;
        reason = r;
        ssp::ToolResult res;
        res.data = Value::object();
        return res;
    }
};

struct Rig {
    ssp::SchemaCatalog catalog;
    FakeAnalyzer analyzer;
    FakeProposer proposer;
    ssp::RefxProvider provider{catalog, analyzer, proposer};
    testing::NeverCancelledCtx ctx;
    Rig() {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
    }
    ssp::ToolResult call(const char* tool, const char* args) {
        return provider.call(tool, parse_or_null(args), ctx);
    }
};

bool forbidden_name(const std::string& k) {
    return k == "path" || k == "audio" || k == "file" || k == "uri" || k == "url" ||
           k == "filename" || k == "dir";
}

// Every property name that a schema declares, at any depth.
bool names_clean(const Value& schema) {
    if (schema.is_array()) {
        for (const Value& v : schema.items())
            if (!names_clean(v)) return false;
        return true;
    }
    if (!schema.is_object()) return true;
    for (const auto& [key, sub] : schema.members()) {
        if (key == "properties" && sub.is_object())
            for (const auto& [name, ignored] : sub.members()) {
                (void)ignored;
                if (forbidden_name(name)) {
                    std::fprintf(stderr, "schema declares \"%s\"\n", name.c_str());
                    return false;
                }
            }
        if (!names_clean(sub)) return false;
    }
    return true;
}

Value read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return parse_or_null(text.str());
}

// The output has no audio and no path field: not in the wrapper, not in the
// report schema (plan 3.3, schema test).
int test_output_schemas_have_no_audio_or_path() {
    CHECK(names_clean(read_file(std::string(SSP_SCHEMA_DIR) + "/resource.refx_result.schema.json")));
    const Value report_schema = read_file(REFX_SCHEMA);
    CHECK(report_schema.is_object());
    CHECK(names_clean(report_schema));
    return 0;
}

int test_input_schema() {
    Rig rig;
    const ssp::ToolSpec* spec = rig.catalog.find("analyze.reference_fx");
    CHECK(spec && spec->kind == "action");
    std::string why;
    CHECK(ssp::check_schema(spec->input_schema, why));
    CHECK(ssp::validate(spec->input_schema, parse_or_null(R"({"reference":"lib:1","budget_s":60})"), why));
    CHECK(!ssp::validate(spec->input_schema, parse_or_null(R"({"budget_s":60})"), why));
    CHECK(!ssp::validate(spec->input_schema, parse_or_null(R"({"reference":"x","roles":["theremin"]})"), why));
    CHECK(!ssp::validate(spec->input_schema, parse_or_null(R"({"reference":"x","path":"/a"})"), why));
    const ssp::ToolSpec* plan = rig.catalog.find("plan.propose");
    CHECK(plan && ssp::check_schema(plan->input_schema, why));
    CHECK(ssp::validate(plan->input_schema, parse_or_null(R"({"family":"space","from_refx":"r0123456789ab"})"), why));
    CHECK(ssp::validate(plan->input_schema, parse_or_null(R"({"family":"gain"})"), why));
    return 0;
}

int test_analyze_returns_id_and_numbers_only() {
    Rig rig;
    const ssp::ToolResult r =
        rig.call("analyze.reference_fx", R"({"reference":"lib:1","roles":["vocal"],"budget_s":30})");
    CHECK(!r.is_error);
    CHECK(r.data.find("report_id")->text() == "r" + kSha.substr(0, 12));
    CHECK(r.data.find("report")->find("format")->text() == "sonora.refx/1");
    CHECK(ssp::refx_forbidden_key(r.data).empty());
    CHECK(rig.analyzer.last.reference == "lib:1");
    CHECK(rig.analyzer.last.roles.size() == 1 && rig.analyzer.last.budget_s == 30.0);
    // The reference the owner named is never echoed back.
    CHECK(r.data.find("reference") == nullptr);
    return 0;
}

int test_a_path_or_audio_field_never_leaves() {
    for (const char* key : {"path", "audio", "source_file", "Path"}) {
        Rig rig;
        rig.analyzer.report = report_with(key);
        const ssp::ToolResult r = rig.call("analyze.reference_fx", R"({"reference":"lib:1"})");
        CHECK(r.is_error && r.word == ssp::kWordRefxUnavailable);
        CHECK(r.data.is_null() || r.data.find("report") == nullptr);
        // And it is not a report the planner will accept.
        CHECK(rig.call("plan.propose", R"({"family":"space","from_refx":"raaaaaaaaaaaa"})").is_error);
    }
    Rig rig;
    CHECK(ssp::refx_forbidden_key(parse_or_null(R"({"a":[{"b":{"audio_path":"x"}}]})")) == "audio_path");
    CHECK(ssp::refx_forbidden_key(parse_or_null(R"({"profile":1,"sample_rate":2})")).empty());
    return 0;
}

int test_analyzer_failures_are_refusals() {
    Rig rig;
    rig.analyzer.ok = false;
    ssp::ToolResult r = rig.call("analyze.reference_fx", R"({"reference":"lib:1"})");
    CHECK(r.is_error && r.word == ssp::kWordRefxUnavailable);
    rig.analyzer.ok = true;
    rig.analyzer.report = parse_or_null(R"({"format":"other/1"})");
    r = rig.call("analyze.reference_fx", R"({"reference":"lib:1"})");
    CHECK(r.is_error);
    rig.analyzer.report = parse_or_null(R"({"format":"sonora.refx/1","reference":{"sha256":"zz"}})");
    r = rig.call("analyze.reference_fx", R"({"reference":"lib:1"})");
    CHECK(r.is_error);
    CHECK(ssp::refx_report_id(parse_or_null("{}")).empty());
    return 0;
}

int test_plan_from_refx() {
    Rig rig;
    const std::string id = "r" + kSha.substr(0, 12);
    const std::string args = R"({"family":"space","from_refx":")" + id + R"(","intent":"match it"})";
    // Unknown until analysed: the engine is never asked.
    ssp::ToolResult r = rig.call("plan.propose", args.c_str());
    CHECK(r.is_error && r.word == ssp::kWordUnknownReport && rig.proposer.calls == 0);
    CHECK(!rig.call("analyze.reference_fx", R"({"reference":"lib:1"})").is_error);
    r = rig.call("plan.propose", args.c_str());
    CHECK(!r.is_error && rig.proposer.calls == 1);
    CHECK(rig.proposer.style == "refx:" + id && rig.proposer.reason == "match it");
    // from_refx needs the space family; without it this provider does not plan.
    r = rig.call("plan.propose", (R"({"family":"gain","from_refx":")" + id + R"("})").c_str());
    CHECK(r.is_error && r.word == ssp::kWordInvalidArguments);
    r = rig.call("plan.propose", R"({"family":"gain"})");
    CHECK(r.is_error && r.word == ssp::kWordUnsupported);
    // An id that cannot be a style tag is refused before any lookup.
    r = rig.call("plan.propose", R"({"family":"space","from_refx":"../etc/passwd"})");
    CHECK(r.is_error && r.word == ssp::kWordInvalidArguments);
    CHECK(rig.proposer.calls == 1);
    return 0;
}

// ADR-0349: the analysis registers its reverb as refx:<report_id>, with the
// report's numbers in the engine's units, nothing filled in.
int test_analysis_registers_the_style() {
    Rig rig;
    const std::string id = "r" + kSha.substr(0, 12);
    const ssp::ToolResult r = rig.call("analyze.reference_fx", R"({"reference":"/m/a.wav"})");
    CHECK(!r.is_error && r.data.find("style_id") && r.data.find("style_id")->text() == "refx:" + id);
    CHECK(r.data.find("style_refused") == nullptr);
    CHECK(rig.proposer.registered.size() == 1);
    const sonora::api::RefStyleRegistration& s = rig.proposer.registered.at(0);
    CHECK(s.tag == id && s.decay_s == 1.5 && s.predelay_ms == 10.0 && s.size == 0.7 &&
          s.low_cut_hz == 150.0 && s.high_cut_hz == 20000.0 && s.width == 1.0);
    CHECK(std::fabs(s.wet_db - 20.0 * std::log10(0.2)) < 1e-12);
    // The result still matches what the resource schema allows.
    const Value schema = read_file(std::string(SSP_SCHEMA_DIR) + "/resource.refx_result.schema.json");
    std::string why;
    CHECK(ssp::validate(schema, r.data, why));
    return 0;
}

// No reverb, a missing parameter, a 0 % mix or the engine's refusal: the
// report still comes back, the reason says why, and plan.propose refuses
// the id because the engine holds no style for it.
int test_unregistered_style_is_said_and_not_planned() {
    const std::string id = "r" + kSha.substr(0, 12);
    const std::string plan = R"({"family":"space","from_refx":")" + id + R"("})";
    const char* chains[] = {
        "",
        R"(,"chain":[{"role":"vocal","plugin_id":"reverb","params":[{"id":"decay","value":1.5}]}])",
        R"(,"chain":[{"role":"vocal","plugin_id":"reverb","params":[{"id":"decay","value":1.5},)"
        R"({"id":"predelay","value":10},{"id":"size","value":70},{"id":"low_cut","value":150},)"
        R"({"id":"high_cut","value":9000},{"id":"width","value":100},{"id":"mix","value":0}]}])"};
    for (const char* chain : chains) {
        Rig rig;
        rig.analyzer.report = report_with(std::string(), chain);
        const ssp::ToolResult r = rig.call("analyze.reference_fx", R"({"reference":"/m/a.wav"})");
        CHECK(!r.is_error && r.data.find("report") && r.data.find("style_id") == nullptr);
        CHECK(r.data.find("style_refused") && !r.data.find("style_refused")->text().empty());
        CHECK(rig.proposer.registered.empty());
        const ssp::ToolResult p = rig.call("plan.propose", plan.c_str());
        CHECK(p.is_error && p.word == ssp::kWordUnknownReport && rig.proposer.calls == 0);
    }
    Rig rig;
    rig.proposer.refuse_register = "reference style value wet_db is not a finite number in [-60, 0]";
    const ssp::ToolResult r = rig.call("analyze.reference_fx", R"({"reference":"/m/a.wav"})");
    CHECK(!r.is_error && r.data.find("style_refused") &&
          r.data.find("style_refused")->text() == rig.proposer.refuse_register);
    CHECK(rig.call("plan.propose", plan.c_str()).word == ssp::kWordUnknownReport);
    return 0;
}

int test_no_two_providers_claim_a_tool() {
    Rig rig;
    testing::StepClock clock;
    policy::SessionPolicy policy(clock);
    testing::FakeEngine engine;
    bridge::EngineGate gate(engine, policy);
    bridge::AgentSession session(engine, "0123456789abcdef0123456789abcdef", true, policy);
    ssp::AboutProvider about;
    ssp::SessionProvider session_tools(rig.catalog, session, sonora::api::AgentMode::Auto);
    ssp::CommandProvider command_tools(rig.catalog, session);
    ssp::Registry registry({&about, &session_tools, &command_tools, &rig.provider}, gate);
    std::string why;
    if (!registry.valid(why)) std::fprintf(stderr, "registry: %s\n", why.c_str());
    CHECK(registry.valid(why));
    std::set<std::string> names;
    for (const ssp::ToolSpec& t : registry.tools()) names.insert(t.name);
    CHECK(names.count("analyze.reference_fx") == 1 && names.count("plan.propose") == 1);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_output_schemas_have_no_audio_or_path();
    failed += test_input_schema();
    failed += test_analyze_returns_id_and_numbers_only();
    failed += test_a_path_or_audio_field_never_leaves();
    failed += test_analyzer_failures_are_refusals();
    failed += test_plan_from_refx();
    failed += test_analysis_registers_the_style();
    failed += test_unregistered_style_is_said_and_not_planned();
    failed += test_no_two_providers_claim_a_tool();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_refx: ok");
    return 0;
}
