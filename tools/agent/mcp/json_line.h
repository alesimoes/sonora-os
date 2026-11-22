// SPDX-License-Identifier: GPL-3.0-or-later
//
// One JSON value on one line. MCP's stdio transport delimits messages by
// newline, so the canonical writer of common/json (indented, one member per
// line) cannot frame them.
#pragma once

#include <string>

#include <sonora/json/json.h>

namespace sonora::agent::mcp {

// Compact form, no newline inside it: a raw control character in a string
// is escaped, so a track name holding "\n" cannot split a message. A string
// that is not valid UTF-8 is replaced by U+FFFD per bad byte rather than
// sent as bytes the client would refuse.
std::string to_line(const json::Value& v);

}  // namespace sonora::agent::mcp
