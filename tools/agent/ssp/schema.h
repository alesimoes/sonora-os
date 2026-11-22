// SPDX-License-Identifier: GPL-3.0-or-later
//
// The subset of JSON Schema 2020-12 the ssp/1 tool schemas use. Model
// output is untrusted: an argument the schema does not describe is refused
// before the policy or the engine sees it.
//
// Supported keywords: type (string or array of strings), properties,
// required, additionalProperties (false only), enum, const, minimum,
// maximum, exclusiveMinimum, exclusiveMaximum, minLength, maxLength, items
// (one schema), minItems, maxItems. Any other keyword in a schema is an
// error of the schema itself, reported by check_schema(), so a schema
// never silently means less than it says.
#pragma once

#include <string>

#include <sonora/json/json.h>

namespace sonora::agent::ssp {

// True when every keyword of `schema` (recursively) is supported.
bool check_schema(const json::Value& schema, std::string& error);

// True when `value` satisfies `schema`. On false, `error` names the path
// ("$.gain_db") and the rule broken, so the model can correct itself.
bool validate(const json::Value& schema, const json::Value& value,
              std::string& error);

}  // namespace sonora::agent::ssp
