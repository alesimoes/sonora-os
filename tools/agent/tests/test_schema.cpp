// SPDX-License-Identifier: GPL-3.0-or-later
//
// The JSON Schema subset the ssp/1 tools use: what passes, what fails with
// which path, and schemas the validator refuses to half-understand.
#include <string>

#include "../ssp/schema.h"
#include "fakes.h"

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

}  // namespace

int main() {
    int failed = 0;
    failed += test_valid_and_invalid();
    failed += test_unsupported_keywords_are_refused();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_schema: ok");
    return 0;
}
