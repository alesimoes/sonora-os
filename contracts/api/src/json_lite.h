// SPDX-License-Identifier: GPL-3.0-or-later
//
// A strict, small JSON reader and writer for the contract's plain-data
// documents (ADR-0379). sonora_api depends on common/base only (ADR-0007
// §1), so it cannot take common/json. Private to contracts/api.
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace sonora::api::json_lite {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<Value> items;                              // Array
    std::vector<std::pair<std::string, Value>> members;    // Object, in order
};

// False, with `why`, for anything but one JSON value (RFC 8259) with
// optional surrounding white space, nested at most `max_depth`, a duplicate
// object key, or a number that is not finite.
bool parse(const std::string& text, Value& out, std::string& why, int max_depth = 8);

// Appends `s` as a JSON string literal.
void write_string(std::string& out, const std::string& s);
// Appends `v` as "%.17g" in the C locale.
void write_number(std::string& out, double v);

}  // namespace sonora::api::json_lite
