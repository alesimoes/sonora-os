// SPDX-License-Identifier: GPL-3.0-or-later
//
// The JSON Schema subset the ssp/1 tools use: what passes, what fails with
// which path, and schemas the validator refuses to half-understand.
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

#include "../ssp/registry.h"
#include "../ssp/schema.h"
#include "../ssp/schema_catalog.h"
#include "fakes.h"
#include "sonora/api/ssp_file_name.h"

using namespace sonora::agent;
using sonora::json::Value;
using testing::parse_or_null;

namespace {

const char* kInsertParams = R"({
  "type": "object",
  "required": ["insert", "params"],
  "additionalProperties": false,
  "properties": {
    "insert": {"type": "string", "minLength": 1, "maxLength": 32},
    "mode": {"enum": ["set", "nudge"]},
    "params": {
      "type": "array", "minItems": 1, "maxItems": 64,
      "items": {
        "type": "object", "required": ["id", "value"],
        "additionalProperties": false,
        "properties": {
          "id": {"type": "integer", "minimum": 0},
          "value": {"type": "number", "exclusiveMinimum": -100, "maximum": 100}
        }
      }
    }
  }
})";

bool passes(const Value& schema, const char* doc, std::string& why) {
    return ssp::validate(schema, parse_or_null(doc), why);
}

int test_valid_and_invalid() {
    const Value schema = parse_or_null(kInsertParams);
    std::string why;
    CHECK(ssp::check_schema(schema, why));
    CHECK(passes(schema, R"({"insert":"ins:1/2","params":[{"id":3,"value":-2.5}]})", why));
    CHECK(passes(schema, R"({"insert":"i","mode":"nudge","params":[{"id":0,"value":100}]})", why));

    CHECK(!passes(schema, R"({"params":[{"id":3,"value":1}]})", why));
    CHECK(why.find("missing \"insert\"") != std::string::npos);
    CHECK(!passes(schema, R"({"insert":"","params":[{"id":3,"value":1}]})", why));
    CHECK(why.rfind("$.insert", 0) == 0);
    CHECK(!passes(schema, R"({"insert":"i","params":[]})", why));
    CHECK(!passes(schema, R"({"insert":"i","params":[{"id":1.5,"value":1}]})", why));
    CHECK(why.rfind("$.params[0].id", 0) == 0);
    CHECK(!passes(schema, R"({"insert":"i","params":[{"id":1,"value":-100}]})", why));
    CHECK(!passes(schema, R"({"insert":"i","params":[{"id":1,"value":"1"}]})", why));
    CHECK(!passes(schema, R"({"insert":"i","mode":"wild","params":[{"id":1,"value":1}]})", why));
    CHECK(!passes(schema, R"({"insert":"i","params":[{"id":1,"value":1}],"x":1})", why));
    CHECK(!passes(schema, R"([1])", why));
    return 0;
}

int test_unsupported_keywords_are_refused() {
    std::string why;
    CHECK(!ssp::check_schema(parse_or_null(R"({"type":"string","pattern":"^a"})"), why));
    CHECK(why.find("pattern") != std::string::npos);
    CHECK(!ssp::check_schema(
        parse_or_null(R"({"properties":{"a":{"oneOf":[]}}})"), why));
    CHECK(!ssp::check_schema(parse_or_null(R"({"additionalProperties":true})"), why));
    CHECK(ssp::check_schema(parse_or_null(R"({"title":"t","description":"d","type":["string","null"]})"), why));
    return 0;
}

Value read_file(const std::string& path) {
    std::ifstream in(path);
    std::ostringstream text;
    text << in.rdbuf();
    return parse_or_null(text.str());
}

bool has_extension_key(const Value& v) {
    if (v.is_array()) {
        for (const Value& item : v.items())
            if (has_extension_key(item)) return true;
    }
    if (!v.is_object()) return false;
    for (const auto& [key, sub] : v.members()) {
        if (key == "annotations" || key.compare(0, 6, "x-ssp-") == 0) return true;
        if (has_extension_key(sub)) return true;
    }
    return false;
}

// Every schema of docs/protocol/ssp/v1 loads, is plain JSON Schema the
// validator fully understands, and accepts its valid example and refuses
// its invalid one.
int test_catalog_loads_the_published_schemas() {
    ssp::SchemaCatalog catalog;
    std::string why;
    CHECK(catalog.load(SSP_SCHEMA_DIR, why));
    CHECK(catalog.find("resource.session") == nullptr);   // a read, not a tool
    CHECK(catalog.specs().size() >= 30);
    for (const ssp::ToolSpec& spec : catalog.specs()) {
        CHECK(!spec.kind.empty());
        CHECK(ssp::check_schema(spec.input_schema, why));
        CHECK(!has_extension_key(spec.input_schema));
        CHECK(spec.annotations.is_object());
        CHECK(spec.annotations.find("openWorldHint") &&
              !spec.annotations.find("openWorldHint")->as_bool());
        const std::string base = std::string(SSP_SCHEMA_DIR) + "/examples/" + sonora::api::ssp_file_stem(spec.name);
        const Value valid = read_file(base + ".valid.json");
        const Value invalid = read_file(base + ".invalid.json");
        if (!ssp::validate(spec.input_schema, valid, why)) {
            std::fprintf(stderr, "%s: valid example refused: %s\n", spec.name.c_str(), why.c_str());
            return 1;
        }
        CHECK(invalid.is_null() || !ssp::validate(spec.input_schema, invalid, why));
    }
    const ssp::ToolSpec* send = catalog.find("send.add");
    CHECK(send && send->kind == "write" && send->ops.size() == 1 && send->ops[0] == "AddSend");
    CHECK(ssp::mcp_tool_name(send->name) == "send_add");
    CHECK(send->command.empty());
    return 0;
}

// The schemas generated from the command catalogue (x-ssp-kind "command",
// ADR-0341) load as tools that run their own catalogue id.
int test_generated_command_schemas() {
    ssp::SchemaCatalog catalog;
    std::string why;
    CHECK(catalog.load(SSP_SCHEMA_DIR, why));
    const std::vector<ssp::ToolSpec> commands = catalog.commands();
    CHECK(commands.size() >= 140);
    for (const ssp::ToolSpec& c : commands)
        CHECK((c.kind == "command" || c.kind == "action" || c.kind == "transport") &&
              !c.command.empty());
    const ssp::ToolSpec* cut = catalog.find("edit.cut");
    CHECK(cut && cut->command == "edit.cut" && cut->annotations.find("destructiveHint") &&
          cut->annotations.find("destructiveHint")->as_bool());
    CHECK(cut->input_schema.find("x-ssp-command") == nullptr);
    return 0;
}

// The catalogue command a tool runs: coverage.json's command row first,
// else a composite tool's kAgentCommandTools row, else the id itself.
int test_command_tools() {
    ssp::SchemaCatalog catalog;
    std::string why;
    const char* schema = R"({"title":"%s","x-ssp-kind":"%s","type":"object"})";
    for (const auto& [id, kind] : {std::pair<const char*, const char*>{"session.save", "command"},
                                   {"transport.play", "command"},
                                   {"transport.locate", "action"}}) {
        char doc[256];
        std::snprintf(doc, sizeof doc, schema, id, kind);
        CHECK(catalog.add_schema(parse_or_null(doc), why));
    }
    CHECK(catalog.apply_coverage(
        parse_or_null(R"({"entries":[{"id":"transport.locate_to","source":"command","tool":"transport.locate"},)"
                      R"({"id":"AddBus","source":"op","tool":"transport.play"}]})"),
        why));
    CHECK(catalog.find("session.save")->command == "app.save");
    CHECK(catalog.find("transport.play")->command == "transport.play");
    CHECK(catalog.find("transport.locate")->command == "transport.locate_to");
    CHECK(catalog.commands().size() == 3);
    CHECK(!catalog.add_schema(parse_or_null(R"({"title":"x"})"), why));
    CHECK(!catalog.load(std::string(SSP_SCHEMA_DIR) + "/no-such-dir", why));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_valid_and_invalid();
    failed += test_unsupported_keywords_are_refused();
    failed += test_catalog_loads_the_published_schemas();
    failed += test_command_tools();
    failed += test_generated_command_schemas();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_schema: ok");
    return 0;
}
