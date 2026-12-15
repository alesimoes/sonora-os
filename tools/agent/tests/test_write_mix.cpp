// SPDX-License-Identifier: GPL-3.0-or-later
//
// T3c: the mixer, insert and routing write tools over the real ssp/1
// schemas. A value outside its range is refused with its path, never
// clamped; the six ops the contract listed as pending are staged by their
// tools; Careful refuses them and Full admits them.
#include <string>

#include "../policy/session_policy.h"
#include "../ssp/schema.h"
#include "../ssp/schema_catalog.h"
#include "fakes.h"

using namespace sonora::agent;
using sonora::json::Value;
using testing::parse_or_null;
namespace api = sonora::api;

namespace {

struct Pair {
    const char* tool;
    const char* op;
};
constexpr Pair kTools[] = {
    {"insert.replace", "ReplaceInsert"}, {"insert.active", "SetInsertActive"},
    {"insert.key", "SetInsertKey"},      {"insert.state", "SetInsertState"},
    {"monitor.set", "SetMonitorBus"},    {"route.set_hardware", "RouteToHardware"},
};

bool refused(const ssp::SchemaCatalog& c, const char* tool, const char* doc, const char* path) {
    const ssp::ToolSpec* t = c.find(tool);
    std::string why;
    return t && !ssp::validate(t->input_schema, parse_or_null(doc), why) &&
           why.rfind(path, 0) == 0;
}

bool accepted(const ssp::SchemaCatalog& c, const char* tool, const char* doc) {
    const ssp::ToolSpec* t = c.find(tool);
    std::string why;
    return t && ssp::validate(t->input_schema, parse_or_null(doc), why);
}

int test_each_tool_stages_its_op(const ssp::SchemaCatalog& c) {
    for (const Pair& p : kTools) {
        const ssp::ToolSpec* t = c.find(p.tool);
        CHECK(t && t->kind == "write" && t->ops.size() == 1 && t->ops[0] == p.op);
        // As insert.remove's: only a tool that removes an insert is destructive.
        CHECK(t->annotations.find("destructiveHint")->as_bool() ==
              (std::string(p.tool) == "insert.replace"));
    }
    return 0;
}

int test_monitor_and_routing_ranges(const ssp::SchemaCatalog& c) {
    CHECK(accepted(c, "monitor.set", R"({"outputs":[3,4],"gain_db":-144,"pan_law_db":0,"reason":"r"})"));
    CHECK(refused(c, "monitor.set", R"({"outputs":[3,4],"gain_db":24.5,"pan_law_db":-3,"reason":"r"})", "$.gain_db"));
    CHECK(refused(c, "monitor.set", R"({"outputs":[3,4],"gain_db":0,"pan_law_db":1,"reason":"r"})", "$.pan_law_db"));
    CHECK(refused(c, "monitor.set", R"({"outputs":[0,1],"gain_db":0,"pan_law_db":-3,"reason":"r"})", "$.outputs[0]"));
    CHECK(refused(c, "monitor.set", R"({"outputs":[1,65],"gain_db":0,"pan_law_db":-3,"reason":"r"})", "$.outputs[1]"));
    CHECK(refused(c, "monitor.set", R"({"outputs":[1,2,3],"gain_db":0,"pan_law_db":-3,"reason":"r"})", "$.outputs"));
    CHECK(accepted(c, "route.set_hardware", R"({"strip":"trk:1","reason":"r"})"));   // the Master
    CHECK(accepted(c, "route.set_hardware", R"({"strip":"trk:1","first":8,"width":1,"reason":"r"})"));
    CHECK(refused(c, "route.set_hardware", R"({"strip":"trk:1","first":0,"reason":"r"})", "$.first"));
    CHECK(refused(c, "route.set_hardware", R"({"strip":"trk:1","first":1,"width":3,"reason":"r"})", "$.width"));
    // Device port names are not a way in: an output is a number.
    CHECK(refused(c, "route.set_hardware", R"({"strip":"trk:1","first":"Out 8","reason":"r"})", "$.first"));
    return 0;
}

int test_insert_arguments(const ssp::SchemaCatalog& c) {
    CHECK(accepted(c, "insert.key", R"({"strip":"trk:1","insert":"ins:1/0","reason":"r"})"));   // unkey
    CHECK(refused(c, "insert.key", R"({"strip":"trk:1","reason":"r"})", "$"));
    CHECK(accepted(c, "insert.state", R"({"insert":"ins:1/0","reason":"r"})"));                  // clear
    CHECK(refused(c, "insert.state", R"({"insert":"ins:1/0","state":"","reason":"r"})", "$.state"));
    // A state is an engine-issued id: no path or digest field exists.
    CHECK(refused(c, "insert.state", R"({"insert":"ins:1/0","file":"/x","reason":"r"})", "$"));
    CHECK(refused(c, "insert.active", R"({"insert":"ins:1/0","active":1,"reason":"r"})", "$.active"));
    CHECK(accepted(c, "insert.replace",
                   R"({"insert":"ins:1/0","uri":"urn:sonora:test:comp","params":[{"id":"gain","value":-3}],"reason":"r"})"));
    CHECK(refused(c, "insert.replace",
                  R"({"insert":"ins:1/0","uri":"urn:sonora:test:comp","params":[{"id":"gain"}],"reason":"r"})", "$.params[0]"));
    return 0;
}

policy::GrantedJob grant(api::AgentProfile profile) {
    return policy::GrantedJob{profile, api::AgentMode::Auto, api::AgentJob::General,
                              api::agent_budget(profile)};
}

int test_profiles(const ssp::SchemaCatalog& c) {
    testing::StepClock clock;
    policy::SessionPolicy p(clock);
    const Value none = Value::object();
    for (const Pair& t : kTools) {
        const ssp::ToolSpec* spec = c.find(t.tool);
        CHECK(spec != nullptr);
        p.job_began(grant(api::AgentProfile::Careful));
        CHECK(!p.admit(*spec, none).allowed);
        p.job_began(grant(api::AgentProfile::Full));
        CHECK(p.admit(*spec, none).allowed);
    }
    return 0;
}

}  // namespace

int main() {
    ssp::SchemaCatalog catalog;
    std::string why;
    CHECK(catalog.load(SSP_SCHEMA_DIR, why));
    const int failed = test_each_tool_stages_its_op(catalog) +
                       test_monitor_and_routing_ranges(catalog) + test_insert_arguments(catalog) +
                       test_profiles(catalog);
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_write_mix: ok");
    return 0;
}
